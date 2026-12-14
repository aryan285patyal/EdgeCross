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

core::StatusReport status_printer() {
    return [last = std::string()](const std::string& text) mutable {
        if (text == last) return;
        last = text;
        std::cout << text + "\n" << std::flush;  // as one piece: other threads may print, too
    };
}

int run_controller(const core::LinkConfig& config, const core::ConnectTo& peer, const ControllerPlatform& platform) {
    core::ControllerInbox inbox;
    net::QuicLink link(config, [&](core::LinkEvent event) { inbox.on_link_event(std::move(event)); });
    const std::unique_ptr<core::RemoteModeControl> capture = platform.start_capture(inbox);
    core::Controller controller({config.device_name, EDGECROSS_VERSION}, inbox, link, *capture, platform.monitors,
                                config.layout, status_printer());

    std::cout << "Connecting to " << peer.host << ", UDP port " << peer.port << ".\n"
              << "  Ctrl+Alt+F12  control the other PC, or come back\n"
              << (config.layout ? "  Scroll Lock   keep the cursor on the PC it is on\n"
                                : "  There is no \"layout\" in the link file, so screen edges do not switch.\n")
              << "  Ctrl+C        stop (only while controlling this PC)\n"
              << std::endl;
    auto next_attempt = std::chrono::steady_clock::now();
    while (!platform.stop_requested()) {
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

}  // namespace edgecross::app
