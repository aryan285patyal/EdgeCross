#pragma once

#include <chrono>
#include <functional>
#include <string>

#include "edgecross/core/input.hpp"

namespace edgecross::core {

// What `edgecross-engine --inject-test` does: proves every kind of input can
// be produced on this machine.
struct InjectTestPlan {
    double x = 0;  // where to move the pointer and click, in desktop logical pixels
    double y = 0;
    int scroll_clicks = 3;  // scrolls down this many clicks, then back up
    std::string text = "Hello from EdgeCross! 123 @#$ ()";
};

using Pause = std::function<void(std::chrono::milliseconds)>;

// Moves to (x, y), clicks, scrolls down and up, then types the text.
// `pause` is called between steps so a person can watch it happen.
void run_inject_test(InputSink& sink, const InjectTestPlan& plan, const Pause& pause);

}  // namespace edgecross::core
