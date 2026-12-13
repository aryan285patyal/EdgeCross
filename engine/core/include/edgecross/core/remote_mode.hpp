#pragma once

#include <atomic>
#include <bitset>
#include <cstdint>
#include <string>

#include "edgecross/core/input.hpp"

namespace edgecross::core {

// What to do with a captured event on the machine where it happened.
enum class Verdict {
    pass,      // let the local machine handle it
    suppress,  // hide it from the local machine
};

// A key combination. A modifier flag means "left or right" of that modifier.
struct Hotkey {
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool meta = false;
    HidUsage key = 0;
};

// The hotkey that switches remote mode on and off until edge switching
// (issue #7) takes over: Ctrl+Alt+F12.
inline constexpr Hotkey default_remote_hotkey{true, true, false, false, hid::f12};

// Lets other threads steer remote mode. Both calls return at once and take
// effect on the capture thread.
class RemoteModeControl {
public:
    virtual ~RemoteModeControl() = default;
    // While remote mode is not allowed, for example because the other device is
    // not connected, the hotkey cannot enter it: the user's input would go
    // nowhere. Disallowing it also leaves it.
    virtual void allow_remote_mode(bool allowed) = 0;
    virtual void leave_remote_mode() = 0;
};

// Receives what the switch decides. Called on the capture thread, inside the
// OS's input hook, so implementations must return quickly.
class CaptureListener {
public:
    virtual ~CaptureListener() = default;
    virtual void on_remote_mode_changed(bool remote) = 0;
    // An event for the remote machine.
    virtual void forward(const InputEvent& event) = 0;
};

// Event counts for logs. They never say which keys were pressed (D26).
struct CaptureStats {
    std::uint64_t mode_switches = 0;
    std::uint64_t passed = 0;
    std::uint64_t suppressed = 0;
    std::uint64_t forwarded_keys = 0;
    std::uint64_t forwarded_buttons = 0;
    std::uint64_t forwarded_motions = 0;
    std::uint64_t forwarded_wheels = 0;
};

[[nodiscard]] std::string describe(const CaptureStats& stats);

// Decides, for every captured event, whether the local machine sees it or it
// is forwarded. Normal mode passes everything through untouched. Remote mode
// suppresses everything and forwards it, except the releases of keys and
// buttons that were already held when remote mode started, which stay local
// so nothing gets stuck on this machine. Leaving remote mode releases on the
// remote machine whatever is still held there. The hotkey itself is never
// passed or forwarded.
//
// Not thread-safe: call everything from the capture thread, except stats()
// and allow(), which any thread may call.
class RemoteModeSwitch {
public:
    RemoteModeSwitch(Hotkey hotkey, CaptureListener& listener);

    Verdict on_key(HidUsage usage, bool pressed);
    Verdict on_button(MouseButton button, bool pressed);
    Verdict on_motion(int dx, int dy);
    Verdict on_wheel(int dx, int dy);
    // Any other event, which is never forwarded (unknown keys, input other
    // programs injected): it stays local in normal mode and is dropped in
    // remote mode.
    Verdict on_other();

    // Does nothing while remote mode is not allowed.
    void enter_remote_mode();
    void leave_remote_mode();
    // Whether remote mode may be entered (it may at first). Does not leave it:
    // that has to happen on the capture thread.
    void allow(bool allowed) noexcept { allowed_.store(allowed); }
    [[nodiscard]] bool remote() const noexcept { return remote_; }

    [[nodiscard]] CaptureStats stats() const;

private:
    static constexpr std::size_t key_count = 0x100;

    // Which keys or buttons are held down, and on which machine.
    template <std::size_t N>
    struct HeldControls {
        std::bitset<N> local;
        std::bitset<N> remote;
    };

    [[nodiscard]] bool hotkey_modifiers_held() const;
    [[nodiscard]] bool held(HidUsage left, HidUsage right) const;
    template <std::size_t N>
    Verdict decide(HeldControls<N>& held, std::size_t index, bool pressed, const InputEvent& event,
                   std::atomic<std::uint64_t>& forwarded_count);
    Verdict count(Verdict verdict);
    void forward(const InputEvent& event, std::atomic<std::uint64_t>& counter);

    Hotkey hotkey_;
    CaptureListener& listener_;
    std::atomic<bool> allowed_{true};
    bool remote_ = false;
    bool hotkey_key_down_ = false;
    HeldControls<key_count> keys_;
    HeldControls<mouse_button_count> buttons_;

    std::atomic<std::uint64_t> mode_switches_{0};
    std::atomic<std::uint64_t> passed_{0};
    std::atomic<std::uint64_t> suppressed_{0};
    std::atomic<std::uint64_t> forwarded_keys_{0};
    std::atomic<std::uint64_t> forwarded_buttons_{0};
    std::atomic<std::uint64_t> forwarded_motions_{0};
    std::atomic<std::uint64_t> forwarded_wheels_{0};
};

}  // namespace edgecross::core
