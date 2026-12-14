#include "real_link.hpp"

#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

#include "edgecross/version.hpp"

#ifdef _WIN32
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/windows_capture.hpp"
#endif
#ifdef __linux__
#include "edgecross/core/controlled.hpp"
#include "edgecross/net/quic_link.hpp"
#include "edgecross/platform/desktop_info.hpp"
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/portal_injector.hpp"
#include "edgecross/platform/restore_token_file.hpp"
#include "injection_failure.hpp"
#endif

namespace edgecross::app {

using namespace std::chrono_literals;

core::LinkConfig load_link_config(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    const std::u8string utf8 = path.u8string();
    const std::string name(utf8.begin(), utf8.end());
    if (!file) throw std::runtime_error("cannot read " + name);
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    try {
        return core::parse_link_config(text, path.parent_path());
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("cannot use " + name + ": " + error.what());
    }
}

#ifdef _WIN32

void run_link(const core::LinkConfig& config, const LinkHost& host) {
    const auto* peer = std::get_if<core::ConnectTo>(&config.role);
    if (peer == nullptr) {
        throw std::runtime_error("Windows can only control the other PC for now: use \"connect\" in the link file");
    }
    const auto start_capture = [&](core::CaptureListener& listener) {
        platform::CaptureOptions options;
        options.switching = config.switching;
        return std::make_unique<platform::WindowsCapture>(listener, options);
    };
    // Windows cannot be controlled yet, so nobody will place its pointer.
    const auto monitors = [] { return core::DeviceMonitors{platform::read_monitors(), false}; };
    run_controller(config, *peer, {start_capture, monitors}, host);
}

#elif defined(__linux__)

void run_link(const core::LinkConfig& config, const LinkHost& host) {
    const auto* listen = std::get_if<core::ListenOn>(&config.role);
    if (listen == nullptr) {
        throw std::runtime_error("Linux can only be controlled for now: use \"listen\" in the link file");
    }

    // GNOME allows no remote control while the screen is locked.
    while (platform::screen_locked()) {
        if (host.stop_requested()) return;
        std::this_thread::sleep_for(500ms);
    }

    core::ControlledInbox inbox(core::controlled_inbox_capacity);
    net::QuicLink link(config, [&](core::LinkEvent event) { inbox.push(std::move(event)); });

    host.report("Asking GNOME for remote control. If a dialog appears, choose \"Share\".");
    std::unique_ptr<platform::PortalInjector> injector;
    try {
        const platform::RestoreTokenFile tokens(platform::RestoreTokenFile::default_path());
        platform::ConnectOptions options;
        options.cancelled = host.stop_requested;
        injector = platform::PortalInjector::connect(tokens, options);
    } catch (const platform::InjectionError&) {
        link.close(core::CloseReason::injection_unavailable);
        throw;
    }
    if (injector == nullptr) return;  // stopped while the dialog was open

    const auto monitors = [&] { return core::DeviceMonitors{platform::read_monitors(), injector->exact_pointer()}; };
    core::Controlled controlled({config.device_name, EDGECROSS_VERSION}, inbox, link, *injector, monitors, host.report,
                                host.state_changed);
    host.state_changed({});
    host.report("Waiting for the other PC on UDP port " + std::to_string(listen->port) + ".");
    try {
        while (!host.stop_requested()) {
            if (const auto locked = host.take_lock_request()) controlled.request_lock(*locked);
            controlled.run_once(10ms);  // returns as soon as something arrived
            injector->process_events_for(0ms);
        }
        controlled.stop(core::CloseReason::normal);
        injector->process_events_for(100ms);  // let the last releases arrive
    } catch (const platform::InjectionError&) {
        controlled.stop(core::CloseReason::injection_unavailable);
        throw;
    }
}

#else

void run_link(const core::LinkConfig&, const LinkHost&) {
    throw std::runtime_error("this only works on Windows and Linux for now");
}

#endif

LinkProblem describe_link_failure(const std::exception& error) {
#ifdef __linux__
    if (const auto* injection = dynamic_cast<const platform::InjectionError*>(&error)) {
        using Kind = platform::InjectionError::Kind;
        if (injection->kind() == Kind::session_closed) {
            std::this_thread::sleep_for(1s);  // locking the screen ends the session before it is done
            if (platform::screen_locked()) return {"Paused until the screen is unlocked", true};
        }
        // The user decided about these two, and asking again would open GNOME's
        // dialog over and over. The others pass, for example right after the login.
        const bool decided = injection->kind() == Kind::permission_denied || injection->kind() == Kind::session_closed;
        return {injection_problem(*injection), !decided};
    }
#endif
    return {std::string("Problem: ") + error.what(), true};  // such as a file that is still missing
}

}  // namespace edgecross::app
