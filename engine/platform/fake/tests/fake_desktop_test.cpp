#include "edgecross/platform/fake_desktop.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

#include "printed_lines.hpp"

using namespace edgecross::core;
using namespace edgecross::platform;
using edgecross::platform::testing::printed_lines;

TEST(FakeDesktop, PrintsWhatItReceives) {
    std::ostringstream out;
    EventPrinter printer(out);
    FakeDesktop desktop(printer);
    desktop.move_to(10, 20.5);
    desktop.move_by(-3, 4);
    desktop.button(MouseButton::right, true);
    desktop.scroll(0, 15);
    desktop.key(hid::a, false);
    EXPECT_EQ(printed_lines(out), (std::vector<std::string>{"move_to 10 20.5", "move_by -3 4", "button right down",
                                                            "scroll 0 15", "key 4 up"}));
}

TEST(FakeDesktop, RefusesPositionsOffItsMonitor) {
    std::ostringstream out;
    EventPrinter printer(out);
    FakeDesktop desktop(printer);
    EXPECT_THROW(desktop.move_to(1920, 0), std::out_of_range);
    EXPECT_THROW(desktop.move_to(0, -1), std::out_of_range);
    EXPECT_TRUE(printed_lines(out).empty());
}
