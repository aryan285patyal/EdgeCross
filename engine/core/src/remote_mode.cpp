#include "edgecross/core/remote_mode.hpp"

#include <cmath>
#include <utility>

namespace edgecross::core {

std::string describe(const CaptureStats& s) {
    return std::to_string(s.mode_switches) + " mode switches; " + std::to_string(s.passed) +
           " passed, " + std::to_string(s.suppressed) + " suppressed; forwarded " +
           std::to_string(s.forwarded_keys) + " key, " + std::to_string(s.forwarded_buttons) +
           " button, " + std::to_string(s.forwarded_motions) + " motion, " +
           std::to_string(s.forwarded_wheels) + " wheel events";
}

RemoteModeSwitch::RemoteModeSwitch(SwitchOptions options, CaptureListener& listener)
    : options_(std::move(options)), listener_(listener) {}

// ---------- Keys and buttons ----------

bool RemoteModeSwitch::held(HidUsage left, HidUsage right) const {
    return keys_down_[left] || keys_down_[right];
}

bool RemoteModeSwitch::modifiers_held(const Hotkey& hotkey) const {
    return (!hotkey.ctrl || held(hid::left_ctrl, hid::right_ctrl)) &&
           (!hotkey.alt || held(hid::left_alt, hid::right_alt)) &&
           (!hotkey.shift || held(hid::left_shift, hid::right_shift)) &&
           (!hotkey.meta || held(hid::left_meta, hid::right_meta));
}

// Runs the hotkey that ends with this key, if its modifiers are held.
bool RemoteModeSwitch::run_hotkey(HidUsage usage) {
    const auto pressed = [&](const Hotkey& hotkey) { return hotkey.key == usage && modifiers_held(hotkey); };
    if (options_.to_remote && pressed(*options_.to_remote)) {
        enter_remote_mode();
    } else if (options_.to_local && pressed(*options_.to_local)) {
        leave_remote_mode();
    } else if (!pressed(options_.toggle)) {
        return false;
    } else if (remote_) {
        leave_remote_mode();
    } else {
        enter_remote_mode();
    }
    return true;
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
    keys_down_[usage] = pressed;

    if (usage == options_.lock_key) {
        if (pressed && !lock_key_down_) set_locked(!locked_);
        lock_key_down_ = pressed;
        return count(Verdict::pass);
    }
    if (usage == hotkey_down_) {  // auto-repeat or release of a hotkey
        if (!pressed) hotkey_down_.reset();
        return count(Verdict::suppress);
    }
    if (pressed && run_hotkey(usage)) {
        hotkey_down_ = usage;
        return count(Verdict::suppress);
    }
    return count(decide(keys_, usage, pressed, KeyEvent{usage, pressed}, forwarded_keys_));
}

Verdict RemoteModeSwitch::on_button(MouseButton button, bool pressed) {
    return count(decide(buttons_, static_cast<std::size_t>(button), pressed,
                        ButtonEvent{button, pressed}, forwarded_buttons_));
}

Verdict RemoteModeSwitch::on_other() { return count(remote_ ? Verdict::suppress : Verdict::pass); }

Verdict RemoteModeSwitch::on_wheel(int dx, int dy) {
    if (!remote_) return count(Verdict::pass);
    forward(WheelEvent{dx, dy}, forwarded_wheels_);
    return count(Verdict::suppress);
}

// ---------- The pointer ----------

CrossingRules RemoteModeSwitch::crossing_rules() const {
    return {!locked_ && buttons_.local.none() && buttons_.remote.none(), options_.dead_corner};
}

// Where the pointer ends up on the canvas when the mouse moves it from
// `start` by as much as `from` to `to`.
CanvasPosition RemoteModeSwitch::moved(const CanvasPosition& start, Point from, Point to) const {
    const Size scale = layout_->millimetres_per_pixel(local_monitor_);
    return layout_->move(start, {(to.x - from.x) * scale.width, (to.y - from.y) * scale.height}, crossing_rules());
}

Verdict RemoteModeSwitch::on_motion(Point from, Point to) {
    if (remote_) {
        move_remote_pointer(from, to);
        return count(Verdict::suppress);
    }
    if (!layout_ || !allowed_) return count(Verdict::pass);
    const auto start = layout_->locate(this_device, from);
    if (!start) return count(Verdict::pass);  // on a monitor the layout does not have
    local_monitor_ = start->monitor;
    const auto target = layout_->locate(this_device, to);
    if (target && target->monitor == start->monitor) return count(Verdict::pass);

    const CanvasPosition end = moved(*start, from, to);
    // Between its own monitors this machine moves the pointer itself.
    if (layout_->device_of(end) == this_device) return count(Verdict::pass);
    enter_at(end);
    return count(Verdict::suppress);
}

bool RemoteModeSwitch::could_cross_at(Point pixel) const {
    if (remote_ || !layout_ || !allowed_) return false;
    const auto start = layout_->locate(this_device, pixel);
    if (!start) return false;
    const Size scale = layout_->millimetres_per_pixel(start->monitor);
    const Point right{2 * scale.width, 0};  // two pixels: past the edge even from the last one
    const Point down{0, 2 * scale.height};
    for (const Point push : {right, Point{-right.x, 0}, down, Point{0, -down.y}}) {
        if (layout_->device_of(layout_->move(*start, push, crossing_rules())) != this_device) return true;
    }
    return false;
}

void RemoteModeSwitch::move_remote_pointer(Point from, Point to) {
    if (from == to) return;
    to = {from.x + (to.x - from.x) * options_.remote_speed, from.y + (to.y - from.y) * options_.remote_speed};
    if (!layout_) {
        // Whole pixels only; the rest counts towards the next movement.
        rest_x_ += to.x - from.x;
        rest_y_ += to.y - from.y;
        const double dx = std::trunc(rest_x_);
        const double dy = std::trunc(rest_y_);
        rest_x_ -= dx;
        rest_y_ -= dy;
        if (dx != 0 || dy != 0) forward(MotionEvent{static_cast<int>(dx), static_cast<int>(dy)}, forwarded_motions_);
        return;
    }
    const CanvasPosition end = moved(*remote_pointer_, from, to);
    if (layout_->device_of(end) == this_device) {
        local_monitor_ = end.monitor;
        end_remote_mode(layout_->pixel_at(end));
        return;
    }
    remote_pointer_ = end;
    const Point pixel = layout_->pixel_at(end);
    forward(PositionEvent{pixel.x, pixel.y}, forwarded_motions_);
}

// ---------- Switching ----------

void RemoteModeSwitch::set_locked(bool locked) {
    if (locked == locked_) return;
    locked_ = locked;
    listener_.on_lock_changed(locked);
}

void RemoteModeSwitch::allow(std::shared_ptr<const Layout> layout) {
    // A new layout of the same devices, such as after a monitor was plugged in
    // or unplugged (issue #13): the pointer stays on the monitor it is on. If
    // that monitor is gone, it goes to another one of the same device, so it
    // is never stranded; without one, control comes back here.
    std::optional<CanvasPosition> pointer;
    std::optional<CanvasPosition> local;
    if (layout_ && layout) {
        if (remote_pointer_) pointer = layout->carry_over(*layout_, *remote_pointer_);
        if (!pointer && remote_) pointer = layout->centre_of(other_device);
        if (local_monitor_ < layout_->monitors().size()) {
            local = layout->carry_over(*layout_, {local_monitor_, layout_->monitors()[local_monitor_].at});
        }
    }
    if (!pointer || !allowed_) leave_remote_mode();
    allowed_ = true;
    layout_ = std::move(layout);
    remote_pointer_ = pointer;
    if (!local && layout_) local = layout_->centre_of(this_device);
    local_monitor_ = local ? local->monitor : 0;
    if (remote_) {
        // Its pixel may have changed with the monitors.
        const Point pixel = layout_->pixel_at(*remote_pointer_);
        forward(PositionEvent{pixel.x, pixel.y}, forwarded_motions_);
    }
}

void RemoteModeSwitch::set_options(SwitchOptions options) {
    if (options.lock_key != options_.lock_key) lock_key_down_ = false;
    options_ = std::move(options);
}

void RemoteModeSwitch::disallow() {
    leave_remote_mode();
    allowed_ = false;
}

void RemoteModeSwitch::enter_remote_mode() {
    if (remote_ || !allowed_) return;
    if (!layout_) return start_remote_mode(std::nullopt);
    // A jump goes to where the pointer was last time.
    if (!remote_pointer_) remote_pointer_ = layout_->centre_of(other_device);
    if (remote_pointer_) enter_at(*remote_pointer_);
}

void RemoteModeSwitch::enter_at(const CanvasPosition& position) {
    remote_pointer_ = position;
    start_remote_mode(layout_->pixel_at(position));
}

void RemoteModeSwitch::start_remote_mode(std::optional<Point> at) {
    remote_ = true;
    mode_switches_.fetch_add(1, std::memory_order_relaxed);
    listener_.on_enter_remote_mode(at);
}

void RemoteModeSwitch::leave_remote_mode() { end_remote_mode(std::nullopt); }

void RemoteModeSwitch::end_remote_mode(std::optional<Point> at) {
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
    listener_.on_leave_remote_mode(at);
}

CaptureStats RemoteModeSwitch::stats() const {
    constexpr auto relaxed = std::memory_order_relaxed;
    return {mode_switches_.load(relaxed),     passed_.load(relaxed),
            suppressed_.load(relaxed),        forwarded_keys_.load(relaxed),
            forwarded_buttons_.load(relaxed), forwarded_motions_.load(relaxed),
            forwarded_wheels_.load(relaxed)};
}

}  // namespace edgecross::core
