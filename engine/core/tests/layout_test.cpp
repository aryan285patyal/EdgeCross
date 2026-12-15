#include "edgecross/core/layout.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

using namespace edgecross::core;

namespace {

constexpr DeviceIndex windows = this_device;
constexpr DeviceIndex ubuntu = 1;

// A high-resolution laptop (10 pixels per mm) with a coarser monitor (4 pixels
// per mm) to its right, which starts 50 mm higher and ends 50 mm lower.
const Monitor laptop{"DISPLAY1", {0, 0}, {3000, 2000}, {300, 200}};
const Monitor desk{"DP-1", {0, 0}, {2000, 1200}, {500, 300}};

const Layout& side_by_side() {
    static const Layout layout({{windows, laptop, {0, 0}}, {ubuntu, desk, {300, -50}}});
    return layout;
}

constexpr CrossingRules no_dead_corner{true, 0};

}  // namespace

TEST(Layout, EdgesConnectOnlyWhereMonitorsTouch) {
    const Layout& layout = side_by_side();
    EXPECT_EQ(layout.neighbour(0, Edge::right, 0), 1u);
    EXPECT_EQ(layout.neighbour(0, Edge::right, 199), 1u);
    EXPECT_EQ(layout.neighbour(0, Edge::left, 100), std::nullopt);
    EXPECT_EQ(layout.neighbour(0, Edge::top, 100), std::nullopt);
    EXPECT_EQ(layout.neighbour(1, Edge::left, 100), 0u);
    EXPECT_EQ(layout.neighbour(1, Edge::left, -10), std::nullopt);  // above the laptop
    EXPECT_EQ(layout.neighbour(1, Edge::left, 220), std::nullopt);  // below it
}

TEST(Layout, EveryEdgeCanConnect) {
    const Monitor square{"M", {0, 0}, {100, 100}, {100, 100}};
    const Layout cross({{windows, square, {0, 0}},
                        {ubuntu, square, {-100, 0}},
                        {ubuntu, square, {100, 0}},
                        {ubuntu, square, {0, -100}},
                        {ubuntu, square, {0, 100}}});
    const CanvasPosition middle{0, {50, 30}};
    EXPECT_EQ(cross.move(middle, {-60, 0}, no_dead_corner).monitor, 1u);
    EXPECT_EQ(cross.move(middle, {60, 0}, no_dead_corner).monitor, 2u);
    EXPECT_EQ(cross.move(middle, {0, -60}, no_dead_corner).monitor, 3u);
    EXPECT_EQ(cross.move(middle, {0, 80}, no_dead_corner).monitor, 4u);
}

TEST(Layout, AGapOfMoreThanAMillimetreDoesNotConnect) {
    const Layout near_by({{windows, laptop, {0, 0}}, {ubuntu, desk, {301, 0}}});
    const Layout far_off({{windows, laptop, {0, 0}}, {ubuntu, desk, {302, 0}}});
    EXPECT_TRUE(near_by.connects_devices());
    EXPECT_FALSE(far_off.connects_devices());
}

TEST(Layout, MonitorsThatOnlyMeetAtACornerDoNotConnect) {
    const Layout diagonal({{windows, laptop, {0, 0}}, {ubuntu, desk, {300, 200}}});
    EXPECT_FALSE(diagonal.connects_devices());
}

TEST(Layout, OverlappingMonitorsAreRefused) {
    try {
        const Layout layout({{windows, laptop, {0, 0}}, {ubuntu, desk, {250, 0}}});
        FAIL() << "should have thrown";
    } catch (const std::invalid_argument& error) {
        EXPECT_STREQ(error.what(), "the monitors DISPLAY1 and DP-1 overlap");
    }
}

// 150 mm down the laptop is 1500 of its pixels. On the desk monitor, which
// starts 50 mm higher, that is 200 mm down: 800 of its pixels. Scaling the
// height proportionally would give 900.
TEST(Layout, CrossingKeepsThePhysicalHeight) {
    const Layout& layout = side_by_side();
    const auto start = layout.locate(windows, {2999, 1500});
    ASSERT_TRUE(start);
    const CanvasPosition end = layout.move(*start, {10.1, 0}, no_dead_corner);
    EXPECT_EQ(layout.device_of(end), ubuntu);
    EXPECT_NEAR(layout.pixel_at(end).x, 40, 0.01);  // 10 mm past the edge
    EXPECT_NEAR(layout.pixel_at(end).y, 800, 0.01);

    const CanvasPosition back = layout.move(end, {-10.1, 0}, no_dead_corner);
    EXPECT_EQ(layout.device_of(back), windows);
    EXPECT_NEAR(layout.pixel_at(back).x, 2999, 0.01);
    EXPECT_NEAR(layout.pixel_at(back).y, 1500, 0.01);
}

TEST(Layout, ADiagonalMoveCrossesWhereItMeetsTheEdge) {
    const CanvasPosition end = side_by_side().move({0, {290, 100}}, {20, 40}, no_dead_corner);
    EXPECT_EQ(end.monitor, 1u);
    EXPECT_DOUBLE_EQ(end.at.x, 310);
    EXPECT_DOUBLE_EQ(end.at.y, 140);
}

TEST(Layout, ThePointerSlidesAlongAnEdgeWithNoNeighbour) {
    const CanvasPosition end = side_by_side().move({1, {310, -40}}, {-50, 20}, no_dead_corner);
    EXPECT_EQ(end.monitor, 1u);  // it meets the edge above the laptop
    EXPECT_DOUBLE_EQ(end.at.x, 300);
    EXPECT_DOUBLE_EQ(end.at.y, -20);
    const CanvasPosition corner = side_by_side().move({0, {10, 10}}, {-50, -50}, no_dead_corner);
    EXPECT_EQ(corner.monitor, 0u);
    EXPECT_EQ(corner.at, (Point{0, 0}));
}

TEST(Layout, ReachingTheFirstPixelIsNotLeaving) {
    const CanvasPosition end = side_by_side().move({1, {310, 100}}, {-10, 0}, no_dead_corner);
    EXPECT_EQ(end.monitor, 1u);
    EXPECT_EQ(side_by_side().pixel_at(end).x, 0);
}

// Sizes that do not divide evenly must not make a slow push fall just short.
TEST(Layout, PushingByOnePixelFromTheLastOneCrosses) {
    for (const double pixels : {1920.0, 2560.0, 2880.0, 3840.0}) {
        for (double mm = 250; mm < 700; ++mm) {
            const Layout row({{windows, {"A", {0, 0}, {pixels, pixels}, {mm, mm}}, {0, 0}},
                              {ubuntu, {"B", {0, 0}, {pixels, pixels}, {mm, mm}}, {mm, 0}}});
            const double pixel = row.millimetres_per_pixel(0).width;
            const CanvasPosition last = *row.locate(windows, {pixels - 1, pixels / 2});
            ASSERT_EQ(row.move(last, {pixel, 0}, no_dead_corner).monitor, 1u) << pixels << " px, " << mm << " mm";
            const CanvasPosition second = *row.locate(ubuntu, {1, pixels / 2});
            const CanvasPosition first = row.move(second, {-pixel, 0}, no_dead_corner);
            ASSERT_EQ(first.monitor, 1u) << pixels << " px, " << mm << " mm";
            ASSERT_EQ(row.move(first, {-pixel, 0}, no_dead_corner).monitor, 0u) << pixels << " px, " << mm << " mm";
        }
    }
}

TEST(Layout, ThePointerCanCrossWhileItSlidesAlongTheFarEnd) {
    const Monitor square{"S", {0, 0}, {100, 100}, {100, 100}};
    const Layout row({{ubuntu, square, {0, 0}}, {ubuntu, square, {100, 0}}});
    const CanvasPosition bottom = row.move({0, {50, 50}}, {0, 500}, no_dead_corner);
    EXPECT_EQ(row.move(bottom, {60, 0}, no_dead_corner).monitor, 1u);
    EXPECT_EQ(row.move(bottom, {60, 5}, no_dead_corner).monitor, 1u);
    const Layout stack({{ubuntu, square, {0, 0}}, {ubuntu, square, {0, 100}}});
    const CanvasPosition right = stack.move({0, {50, 50}}, {500, 0}, no_dead_corner);
    EXPECT_EQ(stack.move(right, {0, 60}, no_dead_corner).monitor, 1u);
}

TEST(Layout, EndsThatDifferByAMillimetreDoNotCatchThePointer) {
    const Layout row({{ubuntu, {"A", {0, 0}, {100, 100}, {100, 100}}, {0, 0}},
                      {ubuntu, {"B", {0, 0}, {100, 99}, {100, 99}}, {100, 0}}});
    const CanvasPosition bottom = row.move({0, {50, 50}}, {0, 500}, no_dead_corner);
    const CanvasPosition end = row.move(bottom, {60, 0}, no_dead_corner);
    EXPECT_EQ(end.monitor, 1u);
    EXPECT_DOUBLE_EQ(end.at.y, 99);
}

TEST(Layout, OneMoveCanCrossSeveralMonitors) {
    const Monitor small{"S", {0, 0}, {100, 100}, {100, 100}};
    const Layout row({{windows, small, {0, 0}}, {ubuntu, small, {100, 0}}, {ubuntu, small, {200, 0}}});
    const CanvasPosition end = row.move({0, {50, 50}}, {200, 0}, no_dead_corner);
    EXPECT_EQ(end.monitor, 2u);
    EXPECT_DOUBLE_EQ(end.at.x, 250);
}

TEST(Layout, DeadCornersDoNotChangeDevice) {
    const CrossingRules rules{true, 20};  // 2 mm on the laptop
    const auto crosses = [&](double y) { return side_by_side().move({0, {299, y}}, {5, 0}, rules).monitor == 1; };
    EXPECT_FALSE(crosses(0));
    EXPECT_FALSE(crosses(1.9));
    EXPECT_TRUE(crosses(2.1));
    EXPECT_TRUE(crosses(197.9));
    EXPECT_FALSE(crosses(198.1));
}

TEST(Layout, DeadCornersDoNotMatterBetweenMonitorsOfOneDevice) {
    const Monitor small{"S", {0, 0}, {100, 100}, {100, 100}};
    const Layout row({{ubuntu, small, {0, 0}}, {ubuntu, small, {100, 0}}});
    EXPECT_EQ(row.move({0, {99, 1}}, {5, 0}, {true, 20}).monitor, 1u);
    EXPECT_EQ(row.move({0, {99, 50}}, {5, 0}, {false, 20}).monitor, 1u);
}

TEST(Layout, ThePointerStaysWhenItMayNotChangeDevice) {
    const CanvasPosition end = side_by_side().move({0, {299, 100}}, {5, 3}, {false, 0});
    EXPECT_EQ(end.monitor, 0u);
    EXPECT_DOUBLE_EQ(end.at.y, 103);
    EXPECT_EQ(side_by_side().pixel_at(end).x, 2999);  // the last pixel, not one past it
}

TEST(Layout, PixelsAreFoundOnTheRightMonitor) {
    const Monitor left{"L", {-1000, 0}, {1000, 1000}, {250, 250}};
    const Monitor main{"M", {0, 0}, {1000, 1000}, {200, 200}};
    const Layout layout({{windows, main, {0, 0}}, {windows, left, {-250, 0}}});
    EXPECT_EQ(layout.locate(windows, {-1, 10})->monitor, 1u);
    EXPECT_EQ(layout.locate(windows, {0, 10})->monitor, 0u);
    EXPECT_FALSE(layout.locate(windows, {1000, 10}));
    EXPECT_FALSE(layout.locate(ubuntu, {10, 10}));
    EXPECT_EQ(layout.pixel_at({1, {-125, 125}}), (Point{-500, 500}));
}

// ---------- compose_layout ----------

namespace {

LayoutConfig with_ubuntu_at(double x, const std::string& device = "Ubuntu", const std::string& monitor = "DP-1") {
    return {{{"Windows", "DISPLAY1", {0, 0}}, {device, monitor, {x, 0}}}};
}

ComposedLayout compose(const LayoutConfig& config) {
    return compose_layout(config, "Windows", {laptop}, "Ubuntu", {desk});
}

std::string first_problem(const ComposedLayout& composed) {
    EXPECT_FALSE(composed.layout);
    return composed.problems.empty() ? "" : composed.problems.front();
}

}  // namespace

TEST(ComposeLayout, PutsTheRealMonitorsWhereTheUserSaid) {
    const ComposedLayout composed = compose(with_ubuntu_at(300));
    EXPECT_TRUE(composed.problems.empty());
    ASSERT_TRUE(composed.layout);
    ASSERT_EQ(composed.layout->monitors().size(), 2u);
    EXPECT_EQ(composed.layout->monitors()[0].device, windows);
    EXPECT_EQ(composed.layout->monitors()[1].device, ubuntu);
    EXPECT_EQ(composed.layout->monitors()[1].monitor, desk);
}

TEST(ComposeLayout, ExplainsWhatIsWrong) {
    EXPECT_EQ(first_problem(compose(with_ubuntu_at(400))),
              "No monitor of Windows touches one of Ubuntu in the layout, so the cursor cannot cross between them.");
    EXPECT_EQ(first_problem(compose(with_ubuntu_at(100))),
              "The layout cannot be used: the monitors DISPLAY1 and DP-1 overlap.");
    EXPECT_EQ(first_problem(compose(with_ubuntu_at(300, "Ubuntu", "HDMI-7"))),
              "The layout does not say where DP-1 of Ubuntu is, so the cursor cannot cross there.");
    EXPECT_EQ(first_problem(compose(with_ubuntu_at(300, "Linux"))),
              "The layout names a PC called \"Linux\", but the PCs are called \"Windows\" and \"Ubuntu\".");
    EXPECT_NE(first_problem(compose_layout(with_ubuntu_at(300), "PC", {laptop}, "PC", {desk})).find("different names"),
              std::string::npos);
}

TEST(ComposeLayout, AnUnpluggedMonitorKeepsItsPlaceQuietly) {
    LayoutConfig config = with_ubuntu_at(300);
    config.placements.push_back({"Ubuntu", "HDMI-7", {800, 0}});
    const ComposedLayout composed = compose(config);
    EXPECT_TRUE(composed.problems.empty());
    ASSERT_TRUE(composed.layout);
    EXPECT_EQ(composed.layout->monitors().size(), 2u);
}

TEST(ComposeLayout, AMonitorWithoutAPlaceIsLeftOut) {
    const Monitor second{"DP-2", {2000, 0}, {2000, 1200}, {500, 300}};
    const ComposedLayout composed =
        compose_layout(with_ubuntu_at(300), "Windows", {laptop}, "Ubuntu", {desk, second});
    ASSERT_TRUE(composed.layout);
    EXPECT_EQ(composed.layout->monitors().size(), 2u);
    ASSERT_EQ(composed.problems.size(), 1u);
    EXPECT_NE(composed.problems[0].find("DP-2 of Ubuntu"), std::string::npos);
}
