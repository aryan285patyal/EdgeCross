#include "edgecross/platform/event_text.hpp"

#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>

using namespace edgecross::core;
using namespace edgecross::platform;

TEST(EventText, SurvivesTheTrip) {
    for (const InputEvent& event :
         {InputEvent{KeyEvent{hid::a, true}}, InputEvent{KeyEvent{hid::right_meta, false}},
          InputEvent{ButtonEvent{MouseButton::left, true}}, InputEvent{ButtonEvent{MouseButton::forward, false}},
          InputEvent{WheelEvent{-30, 120}}, InputEvent{MotionEvent{12, -7}}}) {
        EXPECT_EQ(parse_event(to_text(event)), event) << to_text(event);
    }
    EXPECT_EQ(to_text(KeyEvent{hid::a, true}), "key 4 down");
    EXPECT_EQ(to_text(PositionEvent{1919, 0.5}), "move_to 1919 0.5");
    EXPECT_EQ(to_text(PositionEvent{1e-13, -1e-13}), "move_to 0 0");
    EXPECT_EQ(to_text(PositionEvent{10919.1234, 2}), "move_to 10919.123 2");
}

TEST(EventText, RefusesAnythingElse) {
    for (const char* line : {"", "key", "key 4", "key 4 sideways", "key x down", "key 99999 down", "key 4 down now",
                             "button thumb down", "scroll 1", "move_by 1 x", "move_to 1 2", "jump 1 2"}) {
        EXPECT_THROW((void)parse_event(line), std::invalid_argument) << line;
    }
}

TEST(EventPrinter, PrintsTheTimeInMicroseconds) {
    std::ostringstream out;
    EventPrinter(out).print("key 4 down", EventPrinter::Time(std::chrono::milliseconds(1500)));
    EXPECT_EQ(out.str(), "fake 1500000 key 4 down\n");
}
