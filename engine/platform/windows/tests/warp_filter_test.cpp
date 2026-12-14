#include "warp_filter.hpp"

#include <gtest/gtest.h>

using edgecross::platform::WarpFilter;

TEST(WarpFilter, DropsMovementFromBeforeTheCursorWasMoved) {
    WarpFilter filter;
    EXPECT_FALSE(filter.is_stale({0, 0}, {500, 500}));  // nothing was moved yet
    filter.warped({1280, 800});
    EXPECT_TRUE(filter.is_stale({2500, 700}, {1290, 805}));
    EXPECT_TRUE(filter.is_stale({2500, 700}, {1275, 790}));
    EXPECT_FALSE(filter.is_stale({2500, 700}, {2490, 705}));
}

TEST(WarpFilter, TrustsEverythingOnceMovementStartsFromTheNewPosition) {
    WarpFilter filter;
    filter.warped({1280, 800});
    EXPECT_FALSE(filter.is_stale({2500, 700}, {2490, 705}));
    EXPECT_FALSE(filter.is_stale({1400, 700}, {1290, 800}));
}

TEST(WarpFilter, KeepsMovementWhenTheCursorStayedWhereItWas) {
    WarpFilter filter;
    filter.warped({1280, 800});
    EXPECT_FALSE(filter.is_stale({1280, 800}, {1285, 800}));
}
