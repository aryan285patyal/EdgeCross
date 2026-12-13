#include "edgecross/core/inject_test.hpp"

namespace edgecross::core {

using namespace std::chrono_literals;

void run_inject_test(InputSink& sink, const InjectTestPlan& plan, const Pause& pause) {
    sink.move_to(plan.x, plan.y);
    pause(500ms);

    sink.button(MouseButton::left, true);
    sink.button(MouseButton::left, false);
    pause(500ms);

    for (int i = 0; i < plan.scroll_clicks; ++i) {
        sink.scroll(0, wheel_click);
        pause(150ms);
    }
    for (int i = 0; i < plan.scroll_clicks; ++i) {
        sink.scroll(0, -wheel_click);
        pause(150ms);
    }
    pause(500ms);

    type_text(sink, plan.text);
}

}  // namespace edgecross::core
