#pragma once

#include <memory>
#include <mutex>
#include <optional>

#include "edgecross/core/input.hpp"
#include "edgecross/core/remote_mode.hpp"
#include "edgecross/platform/event_text.hpp"

namespace edgecross::platform {

// A keyboard and mouse operated by a script. Decides with the real
// RemoteModeSwitch, like the Windows hooks, what stays on this machine and what
// goes to the other one. Prints:
//   captured <event>   each event, when the script's hand made it
//   local <event>      what the programs on this machine see of it
//   ready              the other machine is connected, so switching works now
//   control remote     the other machine is controlled now
//   control local      this machine is controlled again
// Thread-safe.
class FakeCapture final : public core::RemoteModeControl, private core::CaptureListener {
public:
    FakeCapture(core::CaptureListener& listener, const core::SwitchOptions& options, EventPrinter& printer);

    // The script presses a key, moves the mouse and so on.
    void perform(const core::InputEvent& event);

    void allow_remote_mode(std::shared_ptr<const core::Layout> layout) override;
    void disallow_remote_mode() override;
    void leave_remote_mode() override;
    void set_locked(bool locked) override;
    void set_options(const core::SwitchOptions& options) override;

private:
    core::Verdict decide(const core::InputEvent& event);
    core::Verdict move(double dx, double dy);

    void on_enter_remote_mode(std::optional<core::Point> at) override;
    void on_leave_remote_mode(std::optional<core::Point> at) override;
    void on_lock_changed(bool locked) override;
    void forward(const core::InputEvent& event) override;

    std::mutex mutex_;  // guards everything below
    core::CaptureListener& listener_;
    EventPrinter& printer_;
    core::RemoteModeSwitch switch_;
    core::Point cursor_;
};

}  // namespace edgecross::platform
