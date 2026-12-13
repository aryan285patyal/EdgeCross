#include "edgecross/core/remote_mode.hpp"

namespace edgecross::core {

std::string describe(const CaptureStats& s) {
    return std::to_string(s.mode_switches) + " mode switches; " + std::to_string(s.passed) +
           " passed, " + std::to_string(s.suppressed) + " suppressed; forwarded " +
           std::to_string(s.forwarded_keys) + " key, " + std::to_string(s.forwarded_buttons) +
           " button, " + std::to_string(s.forwarded_motions) + " motion, " +
           std::to_string(s.forwarded_wheels) + " wheel events";
}

RemoteModeSwitch::RemoteModeSwitch(Hotkey hotkey, CaptureListener& listener)
    : hotkey_(hotkey), listener_(listener) {}

bool RemoteModeSwitch::held(HidUsage left, HidUsage right) const {
    return keys_.local[left] || keys_.remote[left] || keys_.local[right] || keys_.remote[right];
}

bool RemoteModeSwitch::hotkey_modifiers_held() const {
    return (!hotkey_.ctrl || held(hid::left_ctrl, hid::right_ctrl)) &&
           (!hotkey_.alt || held(hid::left_alt, hid::right_alt)) &&
           (!hotkey_.shift || held(hid::left_shift, hid::right_shift)) &&
           (!hotkey_.meta || held(hid::left_meta, hid::right_meta));
}

Verdict RemoteModeSwitch::count(Verdict verdict) {
    (verdict == Verdict::pass ? passed_ : suppressed_).fetch_add(1, std::memory_order_relaxed);
    return verdict;
}

void RemoteModeSwitch::forward(const InputEvent& event, std::atomic<std::uint64_t>& counter) {
    counter.fetch_add(1, std::memory_order_relaxed);
    listener_.forward(event);
}

// The shared rule for keys and buttons; see the class comment.
template <std::size_t N>
Verdict RemoteModeSwitch::decide(HeldControls<N>& held, std::size_t index, bool pressed,
                                 const InputEvent& event, std::atomic<std::uint64_t>& forwarded_count) {
    if (pressed) {
        if (!remote_) {
            held.local[index] = true;
            return Verdict::pass;
        }
        if (held.local[index]) return Verdict::suppress;  // auto-repeat of a key held before remote mode
        held.remote[index] = true;
        forward(event, forwarded_count);
        return Verdict::suppress;
    }
    if (held.local[index]) {
        held.local[index] = false;
        return Verdict::pass;
    }
    if (held.remote[index]) {
        held.remote[index] = false;
        forward(event, forwarded_count);
        return Verdict::suppress;
    }
    return remote_ ? Verdict::suppress : Verdict::pass;
}

Verdict RemoteModeSwitch::on_key(HidUsage usage, bool pressed) {
    if (usage >= key_count) return on_other();

    if (usage == hotkey_.key) {
        if (hotkey_key_down_) {  // auto-repeat or release of the hotkey
            if (!pressed) hotkey_key_down_ = false;
            return count(Verdict::suppress);
        }
        if (pressed && hotkey_modifiers_held()) {
            hotkey_key_down_ = true;
            if (remote_) {
                leave_remote_mode();
            } else {
                enter_remote_mode();
            }
            return count(Verdict::suppress);
        }
    }

    return count(decide(keys_, usage, pressed, KeyEvent{usage, pressed}, forwarded_keys_));
}

Verdict RemoteModeSwitch::on_button(MouseButton button, bool pressed) {
    return count(decide(buttons_, static_cast<std::size_t>(button), pressed,
                        ButtonEvent{button, pressed}, forwarded_buttons_));
}

Verdict RemoteModeSwitch::on_other() { return count(remote_ ? Verdict::suppress : Verdict::pass); }

Verdict RemoteModeSwitch::on_motion(int dx, int dy) {
    if (!remote_) return count(Verdict::pass);
    forward(MotionEvent{dx, dy}, forwarded_motions_);
    return count(Verdict::suppress);
}

Verdict RemoteModeSwitch::on_wheel(int dx, int dy) {
    if (!remote_) return count(Verdict::pass);
    forward(WheelEvent{dx, dy}, forwarded_wheels_);
    return count(Verdict::suppress);
}

void RemoteModeSwitch::enter_remote_mode() {
    if (remote_ || !allowed_.load()) return;
    remote_ = true;
    mode_switches_.fetch_add(1, std::memory_order_relaxed);
    listener_.on_remote_mode_changed(true);
}

void RemoteModeSwitch::leave_remote_mode() {
    if (!remote_) return;
    for (std::size_t usage = 0; usage < key_count; ++usage) {
        if (keys_.remote[usage]) {
            keys_.remote[usage] = false;
            forward(KeyEvent{static_cast<HidUsage>(usage), false}, forwarded_keys_);
        }
    }
    for (std::size_t button = 0; button < mouse_button_count; ++button) {
        if (buttons_.remote[button]) {
            buttons_.remote[button] = false;
            forward(ButtonEvent{static_cast<MouseButton>(button), false}, forwarded_buttons_);
        }
    }
    remote_ = false;
    mode_switches_.fetch_add(1, std::memory_order_relaxed);
    listener_.on_remote_mode_changed(false);
}

CaptureStats RemoteModeSwitch::stats() const {
    constexpr auto relaxed = std::memory_order_relaxed;
    return {mode_switches_.load(relaxed),     passed_.load(relaxed),
            suppressed_.load(relaxed),        forwarded_keys_.load(relaxed),
            forwarded_buttons_.load(relaxed), forwarded_motions_.load(relaxed),
            forwarded_wheels_.load(relaxed)};
}

}  // namespace edgecross::core
