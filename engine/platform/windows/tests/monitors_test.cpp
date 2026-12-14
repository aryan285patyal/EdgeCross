#include "edgecross/platform/monitors.hpp"

#include <windows.h>

#include <gtest/gtest.h>

#include <iostream>

using namespace edgecross;

// Only reads, so it runs everywhere, also on CI machines with a virtual screen.
TEST(ReadMonitors, MatchesTheDesktop) {
    const auto monitors = platform::read_monitors();
    ASSERT_FALSE(monitors.empty());
    std::cout << core::describe(monitors) << '\n';
    EXPECT_EQ(monitors.size(), static_cast<std::size_t>(GetSystemMetrics(SM_CMONITORS)));

    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    bool has_primary = false;
    for (const core::Monitor& monitor : monitors) {
        EXPECT_TRUE(monitor.name.starts_with("DISPLAY") || monitor.name.starts_with("WinDisc")) << monitor.name;
        EXPECT_GT(monitor.millimetres.width, 0);
        EXPECT_GT(monitor.millimetres.height, 0);
        if (monitor.origin == core::Point{0, 0}) {  // where the primary monitor always is
            has_primary = true;
            EXPECT_EQ(monitor.pixels.width, GetSystemMetrics(SM_CXSCREEN));
            EXPECT_EQ(monitor.pixels.height, GetSystemMetrics(SM_CYSCREEN));
        }
    }
    EXPECT_TRUE(has_primary);
}
