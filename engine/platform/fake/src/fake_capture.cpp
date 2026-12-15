#include "edgecross/platform/fake_capture.hpp"

#include <algorithm>
#include <chrono>
#include <type_traits>
#include <utility>
#include <variant>

#include "edgecross/platform/fake_desktop.hpp"

namespace edgecross::platform {

using core::Verdict;

FakeCapture::FakeCapture(core::CaptureListener& listener, const core::SwitchOptions& options, EventPrinter& printer)
    : listener_(listener), printer_(printer), switch_(options, *this) {
    const core::Size size = fake_monitors().front().pixels;
    cursor_ = {size.width / 2, size.height / 2};
}

void FakeCapture::perform(const core::InputEvent& event) {
    const auto now = std::chrono::steady_clock::now();
    const std::lock_guard lock(mutex_);
    const Verdict verdict = decide(event);
    printer_.print("captured " + to_text(event), now);
    if (verdict == Verdict::pass) printer_.print("local " + to_text(event));
}

Verdict FakeCapture::decide(const core::InputEvent& event) {
    return std::visit(
        [&](const auto& e) {
            using Event = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<Event, core::KeyEvent>) {
                return switch_.on_key(e.usage, e.pressed);
            } else if constexpr (std::is_same_v<Event, core::ButtonEvent>) {
                return switch_.on_button(e.button, e.pressed);
            } else if constexpr (std::is_same_v<Event, core::WheelEvent>) {
                return switch_.on_wheel(e.dx, e.dy);
            } else if constexpr (std::is_same_v<Event, core::MotionEvent>) {
                return move(e.dx, e.dy);
            } else {
                static_assert(std::is_same_v<Event, core::PositionEvent>);
                return switch_.on_other();  // a mouse reports movement, never positions
            }
        },
        event);
}

// Like Windows: a movement that is not suppressed takes the cursor along, but
// never off the screen.
Verdict FakeCapture::move(double dx, double dy) {
    const core::Point target{cursor_.x + dx, cursor_.y + dy};
    const Verdict verdict = switch_.on_motion(cursor_, target);
    if (verdict == Verdict::pass) {
        const core::Size size = fake_monitors().front().pixels;
        cursor_ = {std::clamp(target.x, 0.0, size.width - 1), std::clamp(target.y, 0.0, size.height - 1)};
    }
    return verdict;
}

void FakeCapture::allow_remote_mode(std::shared_ptr<const core::Layout> layout) {
    const std::lock_guard lock(mutex_);
    switch_.allow(std::move(layout));
    printer_.print("ready");
}

void FakeCapture::disallow_remote_mode() {
    const std::lock_guard lock(mutex_);
    switch_.disallow();
}

void FakeCapture::leave_remote_mode() {
    const std::lock_guard lock(mutex_);
    switch_.leave_remote_mode();
}

void FakeCapture::set_locked(bool locked) {
    const std::lock_guard lock(mutex_);
    switch_.set_locked(locked);
}

void FakeCapture::set_options(const core::SwitchOptions& options) {
    const std::lock_guard lock(mutex_);
    switch_.set_options(options);
}

void FakeCapture::on_lock_changed(bool locked) { listener_.on_lock_changed(locked); }

void FakeCapture::on_enter_remote_mode(std::optional<core::Point> at) {
    printer_.print("control remote");
    listener_.on_enter_remote_mode(at);
}

void FakeCapture::on_leave_remote_mode(std::optional<core::Point> at) {
    if (at) cursor_ = *at;
    printer_.print("control local");
    listener_.on_leave_remote_mode(at);
}

void FakeCapture::forward(const core::InputEvent& event) { listener_.forward(event); }

}  // namespace edgecross::platform
