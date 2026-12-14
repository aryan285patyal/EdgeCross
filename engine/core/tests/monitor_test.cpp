#include "edgecross/core/monitor.hpp"

#include <gtest/gtest.h>

#include <limits>

using namespace edgecross;
using namespace edgecross::core;

TEST(PhysicalSize, UsesWhatTheMonitorReports) {
    EXPECT_EQ(physical_size({2560, 1600}, {301, 188}, 216), (Size{301, 188}));
}

TEST(PhysicalSize, TurnsTheSizeOfARotatedMonitor) {
    EXPECT_EQ(physical_size({1080, 1920}, {531, 299}, 96), (Size{299, 531}));
}

TEST(PhysicalSize, WorksItOutWhenTheReportMakesNoSense) {
    const Size expected{508, 286};  // 1920 x 1080 pixels at 96 per inch
    EXPECT_EQ(physical_size({1920, 1080}, {0, 0}, 96), expected);
    EXPECT_EQ(physical_size({1920, 1080}, {16, 9}, 96), expected);      // only the aspect ratio
    EXPECT_EQ(physical_size({1920, 1080}, {1600, 900}, 96), expected);  // the same, in disguise
    EXPECT_EQ(physical_size({1920, 1080}, {400, 400}, 96), expected);   // another shape than the pixels
    EXPECT_EQ(physical_size({3840, 2160}, {0, 0}, 192), expected);      // scaled to 200%
}

TEST(MonitorInfo, SurvivesTheTrip) {
    const DeviceMonitors monitors{
        {{"DP-1", {0, 0}, {2560, 1440}, {597, 336}}, {"HDMI-1", {-1080, 120}, {1080, 1920}, {299, 531}}}, true};
    const DeviceMonitors received = from_wire(to_wire(monitors));
    EXPECT_EQ(received.monitors, monitors.monitors);
    EXPECT_TRUE(received.exact_pointer);
}

TEST(MonitorInfo, NonsenseFromThePeerIsLeftOut) {
    const v1::MonitorInfo good = to_wire({{{"DP-1", {0, 0}, {100, 100}, {10, 10}}}, false});
    v1::MonitorInfo info = good;
    info.add_monitors()->set_name("no size");
    v1::Monitor not_a_number = good.monitors(0);
    not_a_number.set_width(std::numeric_limits<double>::quiet_NaN());
    *info.add_monitors() = not_a_number;
    v1::Monitor negative = good.monitors(0);
    negative.set_height_mm(-5);
    *info.add_monitors() = negative;
    v1::Monitor no_whole_pixel = good.monitors(0);
    no_whole_pixel.set_width(0.5);
    *info.add_monitors() = no_whole_pixel;
    EXPECT_EQ(from_wire(info).monitors.size(), 1u);
}

TEST(DescribeMonitors, NamesAndSizes) {
    EXPECT_EQ(describe({{"DP-1", {0, 0}, {2560, 1440}, {597, 336}}, {"HDMI-1", {}, {1920, 1080}, {510, 287}}}),
              "DP-1 (597 x 336 mm), HDMI-1 (510 x 287 mm)");
    EXPECT_EQ(describe(std::vector<Monitor>{}), "none");
}
