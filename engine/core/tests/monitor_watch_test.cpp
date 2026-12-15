#include "edgecross/core/monitor_watch.hpp"

#include <gtest/gtest.h>

#include <chrono>

using namespace edgecross::core;
using namespace std::chrono_literals;

namespace {

const Monitor laptop{"DISPLAY1", {0, 0}, {3000, 2000}, {300, 200}};
const Monitor desk{"DP-1", {0, 0}, {2000, 1200}, {500, 300}};
const Monitor side{"HDMI-1", {2000, 0}, {1920, 1080}, {530, 300}};

const LayoutConfig config{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {300, -50}}, {"Ubuntu", "HDMI-1", {800, -50}}}};

}  // namespace

TEST(MonitorCheck, IsDueOncePerInterval) {
    MonitorCheck check(2s);
    const auto start = MonitorCheck::Clock::time_point{} + 10s;
    check.restart(start);
    EXPECT_FALSE(check.due(start + 1s));
    EXPECT_TRUE(check.due(start + 2s));
    EXPECT_FALSE(check.due(start + 3s));
    EXPECT_TRUE(check.due(start + 4s));
}

TEST(CompareMonitors, FindsWhatWasUnpluggedPluggedInResizedOrRearranged) {
    EXPECT_FALSE(compare_monitors({desk, side}, {desk, side}).any());

    const MonitorChanges unplugged = compare_monitors({desk, side}, {desk});
    EXPECT_EQ(unplugged.unplugged, std::vector<std::string>{"HDMI-1"});
    EXPECT_TRUE(unplugged.plugged_in.empty());

    const MonitorChanges plugged = compare_monitors({desk}, {desk, side});
    EXPECT_EQ(plugged.plugged_in, std::vector<std::string>{"HDMI-1"});

    Monitor smaller = desk;
    smaller.pixels = {1280, 768};
    const MonitorChanges resized = compare_monitors({desk}, {smaller});
    ASSERT_EQ(resized.resized.size(), 1u);
    EXPECT_EQ(resized.resized[0].pixels, (Size{1280, 768}));
    EXPECT_FALSE(resized.rearranged);

    Monitor moved = side;
    moved.origin = {-1920, 0};
    const MonitorChanges rearranged = compare_monitors({desk, side}, {desk, moved});
    EXPECT_TRUE(rearranged.rearranged);
    EXPECT_TRUE(rearranged.resized.empty());
}

TEST(LayoutCrossings, NameTheEdgesOfThisDevice) {
    const Layout layout({{this_device, laptop, {0, 0}}, {other_device, desk, {300, -50}}});
    EXPECT_EQ(layout.crossings(), (std::vector<DeviceCrossing>{{0, Edge::right, 1}}));
    const Layout apart({{this_device, laptop, {0, 0}}, {other_device, desk, {400, 0}}});
    EXPECT_TRUE(apart.crossings().empty());
}

TEST(LayoutCarryOver, KeepsTheSamePlaceOnTheSameMonitor) {
    const Layout before({{this_device, laptop, {0, 0}}, {other_device, desk, {300, -50}}, {other_device, side, {800, -50}}});
    Monitor bigger = desk;
    bigger.millimetres = {600, 400};
    const Layout after({{this_device, laptop, {0, 0}}, {other_device, bigger, {300, -100}}});

    const auto carried = after.carry_over(before, {1, {425, 25}});  // a quarter across, a quarter down
    ASSERT_TRUE(carried);
    EXPECT_EQ(carried->monitor, 1u);
    EXPECT_DOUBLE_EQ(carried->at.x, 450);
    EXPECT_DOUBLE_EQ(carried->at.y, 0);
    EXPECT_FALSE(after.carry_over(before, {2, {900, 0}}));  // HDMI-1 is gone
}

TEST(MonitorsChanged, SaysWhatWasUnpluggedAndWhereThePointerCrossesNow) {
    const Layout layout({{this_device, laptop, {0, 0}}, {other_device, desk, {300, -50}}});
    const Notice notice = monitors_changed("Ubuntu", compare_monitors({desk, side}, {desk}), config, &layout, "Ubuntu");
    EXPECT_EQ(notice.title, "The monitors changed");
    EXPECT_EQ(notice.details,
              "HDMI-1 of Ubuntu was unplugged. The pointer crosses to Ubuntu at the right edge of DISPLAY1.");
}

TEST(MonitorsChanged, KnowsAMonitorThatCameBackFromANewOne) {
    const Layout layout({{this_device, laptop, {0, 0}}, {other_device, desk, {300, -50}}, {other_device, side, {800, -50}}});
    const Monitor fresh{"DP-2", {4000, 0}, {1920, 1080}, {530, 300}};
    const Notice notice =
        monitors_changed("Ubuntu", compare_monitors({desk}, {desk, side, fresh}), config, &layout, "Ubuntu");
    EXPECT_EQ(notice.details,
              "HDMI-1 of Ubuntu is back in its place. DP-2 of Ubuntu is new: drag it to where it stands on the "
              "Layout screen. The pointer crosses to Ubuntu at the right edge of DISPLAY1.");
}

TEST(MonitorsChanged, SaysWhenThePointerCannotCrossAnyMore) {
    Monitor smaller = laptop;
    smaller.pixels = {1920, 1080};
    const Notice notice =
        monitors_changed("Windows", compare_monitors({laptop}, {smaller}), config, nullptr, "Ubuntu");
    EXPECT_EQ(notice.details,
              "DISPLAY1 of Windows now shows 1920 x 1080 pixels. The pointer cannot cross to Ubuntu at an edge now, "
              "only with the hotkey. Arrange the monitors on the Layout screen.");
}
