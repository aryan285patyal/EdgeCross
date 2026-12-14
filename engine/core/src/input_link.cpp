#include "edgecross/core/input_link.hpp"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>

namespace edgecross::core {

namespace {

v1::Button to_wire(MouseButton button) {
    switch (button) {
        case MouseButton::left: return v1::BUTTON_LEFT;
        case MouseButton::right: return v1::BUTTON_RIGHT;
        case MouseButton::middle: return v1::BUTTON_MIDDLE;
        case MouseButton::back: return v1::BUTTON_BACK;
        case MouseButton::forward: return v1::BUTTON_FORWARD;
    }
    return v1::BUTTON_UNSPECIFIED;
}

std::optional<MouseButton> from_wire(v1::Button button) {
    switch (button) {
        case v1::BUTTON_LEFT: return MouseButton::left;
        case v1::BUTTON_RIGHT: return MouseButton::right;
        case v1::BUTTON_MIDDLE: return MouseButton::middle;
        case v1::BUTTON_BACK: return MouseButton::back;
        case v1::BUTTON_FORWARD: return MouseButton::forward;
        default: return std::nullopt;
    }
}

void write(Point point, v1::Position& out) {
    out.set_x(point.x);
    out.set_y(point.y);
}

}  // namespace

// ---------- InputSender ----------

void InputSender::enter(std::optional<Point> at, bool exact_pointer) {
    active_ = true;
    motion_waiting_ = false;
    ++session_;
    sequence_ = 0;
    send_positions_ = at && exact_pointer;
    start_ = position_ = at.value_or(Point{});
    v1::StreamMessage message;
    message.mutable_enter()->set_session(session_);
    if (at) write(*at, *message.mutable_enter()->mutable_at());
    send_message(transport_, message);
}

void InputSender::leave() {
    if (!active_) return;
    active_ = false;
    v1::StreamMessage message;
    message.mutable_leave();
    send_message(transport_, message);
}

void InputSender::send(const InputEvent& event) {
    if (!active_) return;
    v1::StreamMessage message;
    const auto* motion = std::get_if<MotionEvent>(&event);
    const auto* position = std::get_if<PositionEvent>(&event);
    if (motion != nullptr || position != nullptr) {
        position_ = position != nullptr ? Point{position->x, position->y}
                                        : Point{position_.x + motion->dx, position_.y + motion->dy};
        ++sequence_;
        motion_waiting_ = true;
        return;
    }
    if (const auto* button = std::get_if<ButtonEvent>(&event)) {
        message.mutable_button()->set_button(to_wire(button->button));
        message.mutable_button()->set_pressed(button->pressed);
        fill(*message.mutable_button()->mutable_at());
        motion_waiting_ = false;  // it travels with the click
    } else if (const auto* wheel = std::get_if<WheelEvent>(&event)) {
        message.mutable_scroll()->set_dx(wheel->dx);
        message.mutable_scroll()->set_dy(wheel->dy);
        fill(*message.mutable_scroll()->mutable_at());
        motion_waiting_ = false;
    } else if (const auto* key = std::get_if<KeyEvent>(&event)) {
        flush();
        message.mutable_key()->set_hid_usage(key->usage);
        message.mutable_key()->set_pressed(key->pressed);
    }
    send_message(transport_, message);
}

void InputSender::flush() {
    if (!active_ || !motion_waiting_) return;
    motion_waiting_ = false;
    v1::DatagramMessage message;
    fill(*message.mutable_motion());
    transport_.send_datagram(message.SerializeAsString());
}

void InputSender::fill(v1::PointerMotion& motion) const {
    motion.set_session(session_);
    motion.set_sequence(sequence_);
    if (send_positions_) {
        write(position_, *motion.mutable_at());
    } else {
        motion.set_total_dx(std::llround(position_.x - start_.x));
        motion.set_total_dy(std::llround(position_.y - start_.y));
    }
}

// ---------- InputReceiver ----------

void InputReceiver::handle(const v1::StreamMessage& message) {
    if (message.has_enter()) return on_enter(message.enter());
    if (!active_) return;
    switch (message.message_case()) {
        case v1::StreamMessage::kLeave: release_all(); break;
        case v1::StreamMessage::kButton:
            on_motion(message.button().at());
            on_button(message.button());
            break;
        case v1::StreamMessage::kScroll:
            on_motion(message.scroll().at());
            sink_.scroll(message.scroll().dx(), message.scroll().dy());
            break;
        case v1::StreamMessage::kKey: on_key(message.key()); break;
        default: break;
    }
}

void InputReceiver::handle(const v1::DatagramMessage& message) {
    if (!message.has_motion()) return;
    const v1::PointerMotion& motion = message.motion();
    if (active_ && motion.session() == session_) {
        on_motion(motion);
    } else {
        early_motion_ = motion;  // or a late one; its Enter will not come again
    }
}

void InputReceiver::on_enter(const v1::Enter& enter) {
    release_all();
    active_ = true;
    session_ = enter.session();
    sequence_ = 0;
    total_dx_ = 0;
    total_dy_ = 0;
    if (enter.has_at()) place_pointer(enter.at());
    if (const auto motion = std::exchange(early_motion_, std::nullopt)) on_motion(*motion);
}

void InputReceiver::disconnect() {
    early_motion_.reset();
    release_all();
}

void InputReceiver::place_pointer(const v1::Position& at) {
    if (!std::isfinite(at.x()) || !std::isfinite(at.y())) return;
    try {
        sink_.move_to(at.x(), at.y());
    } catch (const std::out_of_range&) {
        // The monitors changed since the other device heard about them.
    }
}

void InputReceiver::on_motion(const v1::PointerMotion& motion) {
    if (motion.session() != session_ || motion.sequence() <= sequence_) return;
    sequence_ = motion.sequence();
    if (motion.has_at()) return place_pointer(motion.at());
    const auto dx = static_cast<double>(motion.total_dx()) - static_cast<double>(total_dx_);
    const auto dy = static_cast<double>(motion.total_dy()) - static_cast<double>(total_dy_);
    total_dx_ = motion.total_dx();
    total_dy_ = motion.total_dy();
    if (dx != 0 || dy != 0) sink_.move_by(dx, dy);
}

void InputReceiver::on_button(const v1::PointerButton& message) {
    const auto button = from_wire(message.button());
    if (!button) return;
    const auto index = static_cast<std::size_t>(*button);
    if (buttons_[index] == message.pressed()) return;
    buttons_[index] = message.pressed();
    sink_.button(*button, message.pressed());
}

void InputReceiver::on_key(const v1::Key& key) {
    const std::uint32_t usage = key.hid_usage();
    if (usage >= keys_.size() || keys_[usage] == key.pressed()) return;
    try {
        sink_.key(static_cast<HidUsage>(usage), key.pressed());
    } catch (const std::invalid_argument&) {
        return;  // this machine has no such key
    }
    keys_[usage] = key.pressed();
}

void InputReceiver::release_all() {
    active_ = false;
    // Forget everything first: if the sink fails, trying again would not help.
    const auto keys = std::exchange(keys_, {});
    const auto buttons = std::exchange(buttons_, {});
    for (std::size_t usage = 0; usage < keys.size(); ++usage) {
        if (keys[usage]) sink_.key(static_cast<HidUsage>(usage), false);
    }
    for (std::size_t button = 0; button < buttons.size(); ++button) {
        if (buttons[button]) sink_.button(static_cast<MouseButton>(button), false);
    }
}

}  // namespace edgecross::core
