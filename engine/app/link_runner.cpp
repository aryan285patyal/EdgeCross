#include "link_runner.hpp"

#include <chrono>
#include <iostream>
#include <string>
#include <utility>

#include "edgecross/core/controller.hpp"
#include "edgecross/net/quic_link.hpp"
#include "edgecross/version.hpp"
#include "exit_codes.hpp"

namespace edgecross::app {

using namespace std::chrono_literals;

namespace {

constexpr auto retry_interval = 2s;

}  // namespace

void print_line(const std::string& text) { std::cout << text + "\n" << std::flush; }

core::StatusReport status_printer() {
    return [last = std::string()](const std::string& text) mutable {
        if (text == last) return;
        last = text;
        print_line(text);
    };
}

int run_controller(const core::LinkConfig& config, const core::ConnectTo& peer, const ControllerPlatform& platform) {
    core::ControllerInbox inbox;
    net::QuicLink link(config, [&](core::LinkEvent event) { inbox.on_link_event(std::move(event)); });
    const std::unique_ptr<core::RemoteModeControl> capture = platform.start_capture(inbox);
    core::Controller controller({config.device_name, EDGECROSS_VERSION}, inbox, link, *capture, platform.monitors,
                                config.layout, status_printer());

    print_line("Connecting to " + peer.host + ", UDP port " + std::to_string(peer.port) + ".");
    auto next_attempt = std::chrono::steady_clock::now();
    while (!platform.stop_requested()) {
        if (const auto now = std::chrono::steady_clock::now(); !link.active() && now >= next_attempt) {
            link.connect();
            next_attempt = now + retry_interval;
        }
        controller.run_once(50ms);
    }
    controller.stop();
    print_line("Stopped.");
    return exit_code::ok;
}

}  // namespace edgecross::app
