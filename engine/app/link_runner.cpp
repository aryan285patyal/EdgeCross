#include "link_runner.hpp"

#include <chrono>
#include <iostream>
#include <string>
#include <utility>

#include "edgecross/core/controller.hpp"
#include "edgecross/core/log.hpp"
#include "edgecross/net/quic_link.hpp"
#include "edgecross/version.hpp"

namespace edgecross::app {

using namespace std::chrono_literals;

namespace {

constexpr auto retry_interval = 2s;
constexpr auto capture_check_interval = 500ms;

}  // namespace

void print_line(const std::string& text) {
    std::cout << text + "\n" << std::flush;
    core::log_info(text);
}

core::StatusReport status_printer() {
    return [last = std::string()](const std::string& text) mutable {
        if (text == last) return;
        last = text;
        print_line(text);
    };
}

void run_controller(const core::LinkConfig& config, const core::ConnectTo& peer, const ControllerPlatform& platform,
                    const LinkHost& host) {
    core::ControllerInbox inbox;
    net::QuicLink link(config, [&](core::LinkEvent event) {
        host.watch_link(event);
        inbox.on_link_event(std::move(event));
    });
    const std::unique_ptr<core::RemoteModeControl> capture = platform.start_capture(inbox);
    core::Controller controller({config.device_name, EDGECROSS_VERSION}, inbox, link, *capture, platform.monitors,
                                config.layout, host.report, host.state_changed);

    controller.set_layout_events(host.layout_events);
    controller.set_notice_report(host.notice);
    controller.set_switching(config.switching, config.speeds);
    controller.set_clipboard(platform.clipboard);
    controller.set_clipboard_sharing(config.share_clipboard);

    host.state_changed({});
    host.report("Connecting to " + peer.host + ", UDP port " + std::to_string(peer.port) + ".");
    auto next_attempt = std::chrono::steady_clock::now();
    auto next_capture_check = next_attempt;
    while (!host.stop_requested()) {
        const auto now = std::chrono::steady_clock::now();
        if (host.take_try_again()) next_attempt = now;
        if (!link.active() && now >= next_attempt) {
            link.connect();
            next_attempt = now + retry_interval;
        }
        if (platform.capture_blocked && now >= next_capture_check) {
            controller.set_capture_blocked(platform.capture_blocked());
            next_capture_check = now + capture_check_interval;
        }
        if (host.take_ask_other_device()) controller.ask_peer_to_try_again();
        if (const auto locked = host.take_lock_request()) controller.set_locked(*locked);
        if (const auto layout = host.take_layout()) controller.share_layout(*layout);
        if (const auto settings = host.take_settings()) {
            controller.set_switching(settings->switching, settings->speeds);
            controller.set_clipboard_sharing(settings->share_clipboard);
        }
        controller.run_once(50ms);
        host.round_trip(controller.round_trip());
    }
    host.round_trip(std::nullopt);
    controller.stop(host.stop_reason());
}

}  // namespace edgecross::app
