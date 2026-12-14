#include "edgecross/platform/fake_desktop.hpp"

#include <cmath>
#include <stdexcept>

namespace edgecross::platform {

std::vector<core::Monitor> fake_monitors() { return {{"FAKE-1", {0, 0}, {1920, 1080}, {508, 286}}}; }

void FakeDesktop::move_to(double x, double y) {
    const core::Size size = fake_monitors().front().pixels;
    if (x < 0 || y < 0 || x >= size.width || y >= size.height) throw std::out_of_range("not on the fake monitor");
    printer_.print(to_text(core::PositionEvent{x, y}));
}

void FakeDesktop::move_by(double dx, double dy) {
    printer_.print(to_text(core::MotionEvent{static_cast<int>(std::lround(dx)), static_cast<int>(std::lround(dy))}));
}

void FakeDesktop::button(core::MouseButton button, bool pressed) {
    printer_.print(to_text(core::ButtonEvent{button, pressed}));
}

void FakeDesktop::scroll(int dx, int dy) { printer_.print(to_text(core::WheelEvent{dx, dy})); }

void FakeDesktop::key(core::HidUsage usage, bool pressed) { printer_.print(to_text(core::KeyEvent{usage, pressed})); }

}  // namespace edgecross::platform
