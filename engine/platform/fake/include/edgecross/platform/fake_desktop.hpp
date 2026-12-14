#pragma once

#include <vector>

#include "edgecross/core/input.hpp"
#include "edgecross/core/monitor.hpp"
#include "edgecross/platform/event_text.hpp"

namespace edgecross::platform {

// The one monitor of every fake machine: "FAKE-1", 1920 x 1080 pixels and
// 508 x 286 mm, so machines placed side by side are 508 mm apart.
[[nodiscard]] std::vector<core::Monitor> fake_monitors();

// A desktop that prints the input it receives instead of acting on it.
class FakeDesktop final : public core::InputSink {
public:
    explicit FakeDesktop(EventPrinter& printer) : printer_(printer) {}

    void move_to(double x, double y) override;
    void move_by(double dx, double dy) override;
    void button(core::MouseButton button, bool pressed) override;
    void scroll(int dx, int dy) override;
    void key(core::HidUsage usage, bool pressed) override;

private:
    EventPrinter& printer_;
};

}  // namespace edgecross::platform
