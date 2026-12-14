#pragma once

#include <functional>
#include <memory>
#include <string>

#include "edgecross/core/link_config.hpp"
#include "edgecross/core/peer_link.hpp"
#include "edgecross/core/remote_mode.hpp"

namespace edgecross::app {

// Prints a line as one piece, because other threads may print at the same time.
void print_line(const std::string& text);

// Prints each message, but not the same one over and over while the other
// device is away.
[[nodiscard]] core::StatusReport status_printer();

// What run_controller() needs from the platform.
struct ControllerPlatform {
    std::function<std::unique_ptr<core::RemoteModeControl>(core::CaptureListener&)> start_capture;
    core::MonitorSource monitors;
    std::function<bool()> stop_requested;
};

// Shares this PC's keyboard and mouse with the other one until a stop is
// requested, and connects again whenever the connection is lost. Returns an
// exit code.
int run_controller(const core::LinkConfig& config, const core::ConnectTo& peer, const ControllerPlatform& platform);

}  // namespace edgecross::app
