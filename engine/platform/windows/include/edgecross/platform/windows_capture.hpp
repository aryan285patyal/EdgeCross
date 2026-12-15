#pragma once

#include <cstdint>
#include <memory>

#include "edgecross/core/remote_mode.hpp"

namespace edgecross::platform {

struct CaptureOptions {
    core::SwitchOptions switching;
    // Also handle input that programs injected (SendInput). Off in real use,
    // so EdgeCross never captures input it or another tool generated; tests
    // turn it on.
    bool accept_injected = false;
};

// How long the hook procedures took, to show they stay far below the time
// after which Windows silently removes a slow low-level hook.
struct HookTiming {
    std::uint64_t calls = 0;
    std::uint64_t slowest_microseconds = 0;
};

// Captures the keyboard and mouse of this Windows session with low-level
// hooks (WH_KEYBOARD_LL, WH_MOUSE_LL) on a dedicated thread, and runs every
// event through a core::RemoteModeSwitch.
//
// In remote mode the cursor is hidden and held at the centre of the primary
// monitor; each mouse move is turned into a delta from that point, which
// includes Windows pointer acceleration (D16). Leaving remote mode shows the
// cursor again, where it crossed the edge or else where it was before.
//
// `listener` is called on the hook thread and must return quickly. Only one
// WindowsCapture can exist at a time.
class WindowsCapture final : public core::RemoteModeControl {
public:
    // Throws std::system_error if the hooks cannot be installed, and
    // std::logic_error if another WindowsCapture exists.
    explicit WindowsCapture(core::CaptureListener& listener, CaptureOptions options = {});
    ~WindowsCapture() override;  // leaves remote mode, removes the hooks, restores the cursor

    WindowsCapture(const WindowsCapture&) = delete;
    WindowsCapture& operator=(const WindowsCapture&) = delete;

    // Thread-safe; take effect shortly afterwards on the hook thread.
    void enter_remote_mode();  // does nothing while remote mode is not allowed
    void leave_remote_mode() override;
    void allow_remote_mode(std::shared_ptr<const core::Layout> layout) override;
    void disallow_remote_mode() override;
    // Also switches Scroll Lock's light.
    void set_locked(bool locked) override;
    void set_options(const core::SwitchOptions& options) override;

    [[nodiscard]] bool remote() const noexcept;
    // Whether an app running as administrator hides the input while the user
    // wants to control the other machine: in remote mode, or at its edge.
    [[nodiscard]] bool input_blocked() const noexcept;
    [[nodiscard]] core::CaptureStats stats() const;
    [[nodiscard]] HookTiming timing() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace edgecross::platform
