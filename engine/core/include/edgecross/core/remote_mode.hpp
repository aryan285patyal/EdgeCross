#pragma once

#include <atomic>
#include <bitset>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "edgecross/core/hotkey.hpp"
#include "edgecross/core/input.hpp"
#include "edgecross/core/layout.hpp"

namespace edgecross::core {

// What to do with a captured event on the machine where it happened.
enum class Verdict {
    pass,      // let the local machine handle it
    suppress,  // hide it from the local machine
};

struct SwitchOptions {
    Hotkey toggle = default_remote_hotkey;  // to the other machine, or back
    std::optional<Hotkey> to_remote;        // jump to the remote machine
    std::optional<Hotkey> to_local;         // jump to this machine
    // Pixels at both ends of a screen edge where the pointer does not switch,
    // so reaching for a button in a corner does not leave the machine (D7).
    double dead_corner = 20;
    // Locks the pointer to the machine it is on, and unlocks it. It always
    // stays local. None: only the tray menu locks.
    std::optional<HidUsage> lock_key = hid::scroll_lock;
    // How much faster the pointer moves on the remote machine than the mouse
    // moves it here, on top of the same physical speed (issue #14).
    double remote_speed = 1;
};

// Lets other threads steer remote mode. All calls return at once and take
// effect on the capture thread, in order.
class RemoteModeControl {
public:
    virtual ~RemoteModeControl() = default;
    // The other device is ready to be controlled. With a layout, the pointer
    // switches at the edges where the monitors touch. Without one (null), only
    // hotkeys switch.
    virtual void allow_remote_mode(std::shared_ptr<const Layout> layout) = 0;
    // The other device cannot be controlled, for example because it is not
    // connected: the user's input would go nowhere. Also leaves remote mode.
    virtual void disallow_remote_mode() = 0;
    virtual void leave_remote_mode() = 0;
    // Locks the pointer to the machine it is on, or unlocks it, like Scroll Lock.
    virtual void set_locked(bool locked) = 0;
    // New hotkeys, dead corners, lock key or speed (docs/settings.md).
    virtual void set_options(const SwitchOptions& options) = 0;
};

// Receives what the switch decides. Called on the capture thread, inside the
// OS's input hook, so implementations must return quickly.
class CaptureListener {
public:
    virtual ~CaptureListener() = default;
    // `at` is where the pointer appears on the remote machine, in its desktop
    // pixels. Empty without a layout: then the pointer starts where it is.
    virtual void on_enter_remote_mode(std::optional<Point> at) = 0;
    // `at` is where the pointer appears on this machine. Empty if it goes back
    // to where it was before remote mode.
    virtual void on_leave_remote_mode(std::optional<Point> at) = 0;
    virtual void on_lock_changed(bool locked) = 0;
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
// is forwarded, and when to switch between the two.
//
// Normal mode passes everything through untouched. Remote mode suppresses
// everything and forwards it, except the releases of keys and buttons that
// were already held when remote mode started, which stay local so nothing gets
// stuck on this machine. Leaving remote mode releases on the remote machine
// whatever is still held there. Hotkeys are never passed or forwarded.
//
// With a layout, pushing the pointer past an edge that touches a monitor of the
// other machine switches. In remote mode the switch tracks where the pointer is
// on the layout (D30) and forwards exact positions. Edges do not switch while a
// mouse button is held, so a drag never ends halfway, nor while Scroll Lock is
// on. Scroll Lock itself always stays local, so that its light shows the lock.
//
// Not thread-safe: call everything from the capture thread, except stats().
class RemoteModeSwitch {
public:
    RemoteModeSwitch(SwitchOptions options, CaptureListener& listener);

    Verdict on_key(HidUsage usage, bool pressed);
    Verdict on_button(MouseButton button, bool pressed);
    // The pointer is at `from` and would move to `to`, in this machine's
    // desktop pixels. `to` may be outside every monitor.
    Verdict on_motion(Point from, Point to);
    Verdict on_wheel(int dx, int dy);
    // Any other event, which is never forwarded (unknown keys, input other
    // programs injected): it stays local in normal mode and is dropped in
    // remote mode.
    Verdict on_other();

    // New options, such as from the Settings screen. Keys that are held keep
    // going where they went.
    void set_options(SwitchOptions options);
    [[nodiscard]] const SwitchOptions& options() const noexcept { return options_; }

    // See RemoteModeControl. Remote mode is allowed without a layout at first.
    void allow(std::shared_ptr<const Layout> layout);
    void disallow();

    void enter_remote_mode();  // does nothing while remote mode is not allowed
    void leave_remote_mode();
    [[nodiscard]] bool remote() const noexcept { return remote_; }

    // Whether a push in some direction would take the pointer from this pixel
    // to the remote machine.
    [[nodiscard]] bool could_cross_at(Point pixel) const;

    // Whether the pointer is locked to the current machine. Call it with the
    // state of Scroll Lock at the start; key presses keep it up to date.
    void set_locked(bool locked);
    [[nodiscard]] bool locked() const noexcept { return locked_; }

    [[nodiscard]] CaptureStats stats() const;

private:
    static constexpr std::size_t key_count = 0x100;

    // Which keys or buttons are held down, and on which machine.
    template <std::size_t N>
    struct HeldControls {
        std::bitset<N> local;
        std::bitset<N> remote;
    };

    [[nodiscard]] bool held(HidUsage left, HidUsage right) const;
    [[nodiscard]] bool modifiers_held(const Hotkey& hotkey) const;
    bool run_hotkey(HidUsage usage);
    [[nodiscard]] CrossingRules crossing_rules() const;
    [[nodiscard]] CanvasPosition moved(const CanvasPosition& start, Point from, Point to) const;
    void enter_at(const CanvasPosition& position);
    void start_remote_mode(std::optional<Point> at);
    void end_remote_mode(std::optional<Point> at);
    void move_remote_pointer(Point from, Point to);
    template <std::size_t N>
    Verdict decide(HeldControls<N>& held, std::size_t index, bool pressed, const InputEvent& event,
                   std::atomic<std::uint64_t>& forwarded_count);
    Verdict count(Verdict verdict);
    void forward(const InputEvent& event, std::atomic<std::uint64_t>& counter);

    SwitchOptions options_;
    CaptureListener& listener_;
    bool allowed_ = true;
    bool remote_ = false;
    bool locked_ = false;
    bool lock_key_down_ = false;
    // What is left of scaled movement in whole pixels, without a layout.
    double rest_x_ = 0;
    double rest_y_ = 0;
    std::optional<HidUsage> hotkey_down_;  // a hotkey's last key, until it is released
    // Every key that is physically down. Unlike keys_, it does not change when
    // the mode does, so hotkeys can follow each other with Ctrl still held.
    std::bitset<key_count> keys_down_;
    HeldControls<key_count> keys_;
    HeldControls<mouse_button_count> buttons_;

    std::shared_ptr<const Layout> layout_;
    // Where the pointer is on the remote machine, or was when it left.
    std::optional<CanvasPosition> remote_pointer_;
    // The local monitor the pointer was last on. Its pixel size turns mouse
    // movement into millimetres, so the speed stays the same across the edge.
    std::size_t local_monitor_ = 0;

    std::atomic<std::uint64_t> mode_switches_{0};
    std::atomic<std::uint64_t> passed_{0};
    std::atomic<std::uint64_t> suppressed_{0};
    std::atomic<std::uint64_t> forwarded_keys_{0};
    std::atomic<std::uint64_t> forwarded_buttons_{0};
    std::atomic<std::uint64_t> forwarded_motions_{0};
    std::atomic<std::uint64_t> forwarded_wheels_{0};
};

}  // namespace edgecross::core
