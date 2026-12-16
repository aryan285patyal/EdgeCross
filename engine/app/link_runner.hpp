#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "edgecross/core/clipboard.hpp"
#include "edgecross/core/link_config.hpp"
#include "edgecross/core/monitor_watch.hpp"
#include "edgecross/core/peer_link.hpp"
#include "edgecross/core/remote_mode.hpp"
#include "edgecross/core/shared_layout.hpp"

namespace edgecross::app {

// Prints a line as one piece, because other threads may print at the same time.
void print_line(const std::string& text);

// Prints each message, but not the same one over and over while the other
// device is away.
[[nodiscard]] core::StatusReport status_printer();

// The part of the program that runs a link: what it asks and wants to know.
struct LinkHost {
    std::function<bool()> stop_requested;
    core::StatusReport report;
    // Called for the first time when the link is up and waits for the other PC.
    core::LinkStateReport state_changed = [](const core::LinkState&) {};
    // Returns once whether to lock the pointer, after the user asked for it.
    std::function<std::optional<bool>()> take_lock_request = [] { return std::optional<bool>(); };
    // Return once whether the user chose "Try again", or asked the other
    // device to (FixAction::ask_other_device).
    std::function<bool()> take_try_again = [] { return false; };
    std::function<bool()> take_ask_other_device = [] { return false; };
    // If set, a device that cannot take input keeps the connection and tells
    // the other one why (docs/problems.md) until the user or the other device
    // tries again, or the problem may have passed. Otherwise run_link() throws.
    bool answer_problems = false;
    // Sees every event of the link, on the network's threads, before the link
    // does. Must return quickly.
    std::function<void(const core::LinkEvent&)> watch_link = [](const core::LinkEvent&) {};
    // Why the link closes once a stop was requested, for the other device.
    std::function<core::CloseReason()> stop_reason = [] { return core::CloseReason::normal; };
    // The round trip to the other device, often; unknown while not connected.
    std::function<void(std::optional<std::chrono::microseconds>)> round_trip =
        [](std::optional<std::chrono::microseconds>) {};
    // What the link learns for the layout editor (docs/layout.md).
    core::LayoutEvents layout_events = {};
    // Returns the shared layout once after it changed, and at the start.
    std::function<std::optional<core::SharedLayout>()> take_layout = [] {
        return std::optional<core::SharedLayout>();
    };
    // What a monitor plugged in or unplugged did to the layout (issue #13).
    core::NoticeReport notice = [](const core::Notice&) {};
    // Returns the settings once after the Settings screen changed them
    // (docs/settings.md); only their switching options and speeds are used.
    std::function<std::optional<core::LinkConfig>()> take_settings = [] { return std::optional<core::LinkConfig>(); };
};

// What run_controller() needs from the platform.
struct ControllerPlatform {
    std::function<std::unique_ptr<core::RemoteModeControl>(core::CaptureListener&)> start_capture;
    core::MonitorSource monitors;
    // Whether the capture cannot see input that should go to the other device
    // right now. May be empty.
    std::function<bool()> capture_blocked = {};
    // This device's clipboard, shared with the other one; null if there is none.
    core::Clipboard* clipboard = nullptr;
};

// Shares this PC's keyboard and mouse with the other one until a stop is
// requested, and connects again whenever the connection is lost.
void run_controller(const core::LinkConfig& config, const core::ConnectTo& peer, const ControllerPlatform& platform,
                    const LinkHost& host);

}  // namespace edgecross::app
