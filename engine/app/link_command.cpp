#include "link_command.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "edgecross/core/link_config.hpp"
#include "edgecross/core/peer_link.hpp"
#include "edgecross/net/quic_link.hpp"
#include "edgecross/version.hpp"
#include "exit_codes.hpp"
#include "stop_request.hpp"

#ifdef _WIN32
#include "edgecross/core/controller.hpp"
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/windows_capture.hpp"
#endif
#ifdef __linux__
#include "edgecross/core/controlled.hpp"
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/portal_injector.hpp"
#include "edgecross/platform/restore_token_file.hpp"
#include "injection_failure.hpp"
#endif

namespace edgecross::app {

namespace {

using namespace std::chrono_literals;

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine --link <file>\n"
           "\n"
           "Connects this PC with the one described in the link file and shares the\n"
           "keyboard and mouse of the Windows PC. Push its cursor past a screen edge, or\n"
           "press Ctrl+Alt+F12 there, to switch between the two PCs. docs/link.md\n"
           "explains the file, the monitor layout and how to make certificates.\n"
           "Press Ctrl+C to stop.\n";
}

core::LinkConfig load_link_config(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + path.string());
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    try {
        return core::parse_link_config(text, path.parent_path());
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("cannot use " + path.string() + ": " + error.what());
    }
}

// Prints each message, but not the same one over and over while the other
// device is away.
core::StatusReport status_printer() {
    return [last = std::string()](const std::string& text) mutable {
        if (text == last) return;
        last = text;
        std::cout << text << std::endl;
    };
}

#ifdef _WIN32

constexpr auto retry_interval = 2s;

int run(const core::LinkConfig& config) {
    const auto* peer = std::get_if<core::ConnectTo>(&config.role);
    if (peer == nullptr) {
        throw std::runtime_error("Windows can only control the other PC for now: use \"connect\" in the link file");
    }

    const StopRequest stop;  // destroyed last: closing the window waits until the cursor is back
    core::ControllerInbox inbox;
    net::QuicLink link(config, [&](core::LinkEvent event) { inbox.on_link_event(std::move(event)); });
    platform::CaptureOptions options;
    options.switching = config.switching;
    platform::WindowsCapture capture(inbox, options);
    // Windows cannot be controlled yet, so nobody will place its pointer.
    const auto monitors = [] { return core::DeviceMonitors{platform::read_monitors(), false}; };
    core::Controller controller({config.device_name, EDGECROSS_VERSION}, inbox, link, capture, monitors,
                                config.layout, status_printer());

    std::cout << "Connecting to " << peer->host << ", UDP port " << peer->port << ".\n"
              << "  Ctrl+Alt+F12  control the other PC, or come back\n"
              << (config.layout ? "  Scroll Lock   keep the cursor on the PC it is on\n"
                                : "  There is no \"layout\" in the link file, so screen edges do not switch.\n")
              << "  Ctrl+C        stop (only while controlling this PC)\n"
              << std::endl;
    auto next_attempt = std::chrono::steady_clock::now();
    while (!stop.requested()) {
        if (const auto now = std::chrono::steady_clock::now(); !link.active() && now >= next_attempt) {
            link.connect();
            next_attempt = now + retry_interval;
        }
        controller.run_once(50ms);
    }
    controller.stop();
    std::cout << "Stopped." << std::endl;
    return exit_code::ok;
}

#elif defined(__linux__)

int run(const core::LinkConfig& config) {
    const auto* listen = std::get_if<core::ListenOn>(&config.role);
    if (listen == nullptr) {
        throw std::runtime_error("Linux can only be controlled for now: use \"listen\" in the link file");
    }

    core::ControlledInbox inbox(core::controlled_inbox_capacity);
    net::QuicLink link(config, [&](core::LinkEvent event) { inbox.push(std::move(event)); });

    std::cout << "Asking GNOME for remote control. If a dialog appears, choose \"Share\"." << std::endl;
    std::unique_ptr<platform::PortalInjector> injector;
    try {
        const platform::RestoreTokenFile tokens(platform::RestoreTokenFile::default_path());
        injector = platform::PortalInjector::connect(tokens, {});
    } catch (const platform::InjectionError& error) {
        link.close(core::CloseReason::injection_unavailable);
        return report_injection_error(error);
    }

    const StopRequest stop;  // from here on; before, Ctrl+C ends the program at once
    const auto monitors = [&] { return core::DeviceMonitors{platform::read_monitors(), injector->exact_pointer()}; };
    core::Controlled controlled({config.device_name, EDGECROSS_VERSION}, inbox, link, *injector, monitors,
                                status_printer());
    std::cout << "Waiting for the other PC on UDP port " << listen->port << ". Press Ctrl+C to stop." << std::endl;
    try {
        while (!stop.requested()) {
            controlled.run_once(10ms);  // returns as soon as something arrived
            injector->process_events_for(0ms);
        }
        controlled.stop(core::CloseReason::normal);
        injector->process_events_for(100ms);  // let the last releases arrive
    } catch (const platform::InjectionError& error) {
        controlled.stop(core::CloseReason::injection_unavailable);
        return report_injection_error(error);
    }
    std::cout << "Stopped." << std::endl;
    return exit_code::ok;
}

#else

int run(const core::LinkConfig&) { throw std::runtime_error("this only works on Windows and Linux for now"); }

#endif

}  // namespace

int link_command(std::span<char* const> args) {
    if (args.size() == 1 && std::string_view(args[0]) == "--help") {
        print_usage(std::cout);
        return exit_code::ok;
    }
    if (args.size() != 1) {
        std::cerr << "edgecross-engine --link: needs exactly one link file\n\n";
        print_usage(std::cerr);
        return exit_code::usage;
    }
    try {
        return run(load_link_config(args[0]));
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine --link: " << error.what() << '\n';
        return exit_code::error;
    }
}

}  // namespace edgecross::app
