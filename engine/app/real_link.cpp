#include "real_link.hpp"

#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include "edgecross/core/log.hpp"
#include "edgecross/version.hpp"

#ifdef _WIN32
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/windows_capture.hpp"
#include "edgecross/platform/windows_clipboard.hpp"
#endif
#ifdef __linux__
#include "edgecross/core/controlled.hpp"
#include "edgecross/net/quic_link.hpp"
#include "edgecross/platform/desktop_info.hpp"
#include "edgecross/platform/monitors.hpp"
#include "edgecross/platform/portal_injector.hpp"
#include "edgecross/platform/restore_token_file.hpp"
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
        throw std::runtime_error("Windows can only control the other PC for now");
    }
    const platform::WindowsCapture* capture = nullptr;
    const auto start_capture = [&](core::CaptureListener& listener) {
        platform::CaptureOptions options;
        options.switching = config.switching;
        auto started = std::make_unique<platform::WindowsCapture>(listener, options);
        capture = started.get();
        return started;
    };
    // Only run_controller() asks, while the capture exists.
    const auto capture_blocked = [&] { return capture != nullptr && capture->input_blocked(); };
    // Windows cannot be controlled yet, so nobody will place its pointer.
    const auto monitors = [] { return core::DeviceMonitors{platform::read_monitors(), false}; };
    ControllerPlatform parts{start_capture, monitors, capture_blocked};
    std::unique_ptr<platform::WindowsClipboard> clipboard;
    try {
        clipboard = std::make_unique<platform::WindowsClipboard>();
        parts.clipboard = clipboard.get();
    } catch (const std::system_error& error) {
        core::log_info(std::string("cannot open the clipboard: ") + error.what());
        host.report("The clipboard cannot be shared on this PC.");
    }
    run_controller(config, *peer, parts, host);
}

#elif defined(__linux__)

namespace {

constexpr auto retry_interval = 10s;

// Stands in for the injector while there is none: nothing is replayed then.
class NoInput final : public core::InputSink {
public:
    void move_to(double, double) override {}
    void move_by(double, double) override {}
    void button(core::MouseButton, bool) override {}
    void scroll(int, int) override {}
    void key(core::HidUsage, bool) override {}
};

core::ProblemKind problem_kind(const platform::InjectionError& error) {
    using Kind = platform::InjectionError::Kind;
    switch (error.kind()) {
        case Kind::permission_denied: return core::ProblemKind::remote_control_denied;
        case Kind::session_closed: return core::ProblemKind::remote_control_stopped;
        case Kind::portal_unavailable:
        case Kind::no_devices: return core::ProblemKind::remote_control_unavailable;
    }
    return core::ProblemKind::remote_control_unavailable;
}

// Keeps telling the other device why this one cannot take input, until it is
// worth asking GNOME again: the user or the other device chose to try again,
// or, for a problem that may pass by itself, some time went by.
void answer_problem(core::Controlled& controlled, const platform::InjectionError& error, const LinkHost& host) {
    if (error.kind() == platform::InjectionError::Kind::session_closed) {
        std::this_thread::sleep_for(1s);  // locking the screen ends the session before it is done
        if (platform::screen_locked()) {
            host.report("Paused until the screen is unlocked.");
            controlled.stop(core::CloseReason::injection_unavailable);
            return;  // run_link() starts by waiting for that
        }
    }
    host.report(std::string("Input injection is not available: ") + error.what() + ".");
    controlled.fail(problem_kind(error));
    // The user decided about these two, and asking again by itself would open
    // GNOME's dialog over and over. The others pass, for example right after the login.
    const bool decided = error.kind() == platform::InjectionError::Kind::permission_denied ||
                         error.kind() == platform::InjectionError::Kind::session_closed;
    const auto give_up = std::chrono::steady_clock::now() + retry_interval;
    host.take_try_again();  // an old one
    while (!host.stop_requested()) {
        if (const auto layout = host.take_layout()) controlled.share_layout(*layout);
        controlled.run_once(100ms);
        if (controlled.take_try_again() || host.take_try_again()) break;
        if (!decided && std::chrono::steady_clock::now() >= give_up) break;
    }
    controlled.stop(core::CloseReason::injection_unavailable);
}

}  // namespace

void run_link(const core::LinkConfig& config, const LinkHost& host) {
    const auto* listen = std::get_if<core::ListenOn>(&config.role);
    if (listen == nullptr) {
        throw std::runtime_error("Linux can only be controlled for now");
    }

    // GNOME allows no remote control while the screen is locked.
    while (platform::screen_locked()) {
        if (host.stop_requested()) return;
        std::this_thread::sleep_for(500ms);
    }

    core::ControlledInbox inbox(core::controlled_inbox_capacity);
    net::QuicLink link(config, [&](core::LinkEvent event) {
        host.watch_link(event);
        inbox.push(std::move(event));
    });

    host.report("Asking GNOME for remote control. If a dialog appears, choose \"Share\".");
    std::unique_ptr<platform::PortalInjector> injector;
    std::optional<platform::InjectionError> failure;
    try {
        const platform::RestoreTokenFile tokens(platform::RestoreTokenFile::default_path());
        platform::ConnectOptions options;
        options.cancelled = host.stop_requested;
        injector = platform::PortalInjector::connect(tokens, options);
        if (injector == nullptr) return;  // stopped while the dialog was open
    } catch (const platform::InjectionError& error) {
        if (!host.answer_problems) {
            link.close(core::CloseReason::injection_unavailable);
            throw;
        }
        failure = error;
    }

    NoInput no_input;
    core::InputSink& sink = injector ? static_cast<core::InputSink&>(*injector) : no_input;
    const auto monitors = [&] {
        return core::DeviceMonitors{platform::read_monitors(), injector && injector->exact_pointer()};
    };
    core::Controlled controlled({config.device_name, EDGECROSS_VERSION}, inbox, link, sink, monitors, host.report,
                                host.state_changed);
    controlled.set_layout_events(host.layout_events);
    controlled.set_notice_report(host.notice);
    if (injector) controlled.set_clipboard(injector->clipboard());
    controlled.set_clipboard_sharing(config.share_clipboard);
    host.state_changed({});
    host.report("Waiting for the other PC on UDP port " + std::to_string(listen->port) + ".");
    if (!failure) {
        try {
            while (!host.stop_requested()) {
                if (const auto locked = host.take_lock_request()) controlled.request_lock(*locked);
                if (const auto layout = host.take_layout()) controlled.share_layout(*layout);
                if (const auto settings = host.take_settings()) {
                    controlled.set_clipboard_sharing(settings->share_clipboard);
                }
                controlled.run_once(10ms);  // returns as soon as something arrived
                injector->process_events_for(0ms);
                host.round_trip(controlled.round_trip());
            }
            host.round_trip(std::nullopt);
            controlled.stop(host.stop_reason());
            injector->process_events_for(100ms);  // let the last releases arrive
            return;
        } catch (const platform::InjectionError& error) {
            if (!host.answer_problems) {
                controlled.stop(core::CloseReason::injection_unavailable);
                throw;
            }
            failure = error;
        }
    }
    answer_problem(controlled, *failure, host);
}

#else

void run_link(const core::LinkConfig&, const LinkHost&) {
    throw std::runtime_error("this only works on Windows and Linux for now");
}

#endif

core::Problem describe_link_failure(const std::exception& error) {
    std::string details = error.what();  // such as "cannot use .../link.json: ..."
    if (!details.empty() && details[0] >= 'a' && details[0] <= 'z') details[0] = static_cast<char>(details[0] - 32);
    return core::setup_problem(details + ". EdgeCross tries again every 10 seconds.");
}

}  // namespace edgecross::app
