#include "edgecross/platform/fake_capture.hpp"

#include <gtest/gtest.h>

#include <memory>

#include "edgecross/platform/fake_desktop.hpp"
#include "printed_lines.hpp"
#include "recording_listener.hpp"

using namespace edgecross::core;
using namespace edgecross::platform;
using edgecross::platform::testing::printed_lines;
using Lines = std::vector<std::string>;

namespace {

class FakeCaptureTest : public ::testing::Test {
protected:
    FakeCaptureTest() {
        const Monitor monitor = fake_monitors().front();
        capture.allow_remote_mode(std::make_shared<const Layout>(
            std::vector<PlacedMonitor>{{this_device, monitor, {0, 0}}, {other_device, monitor, {508, 0}}}));
        EXPECT_EQ(printed_lines(out), Lines{"ready"});
    }

    std::ostringstream out;
    EventPrinter printer{out};
    edgecross::core::testing::RecordingListener listener;
    FakeCapture capture{listener, {}, printer};
};

}  // namespace

TEST_F(FakeCaptureTest, LocalInputReachesThisMachine) {
    capture.perform(KeyEvent{hid::a, true});
    EXPECT_EQ(printed_lines(out), (Lines{"captured key 4 down", "local key 4 down"}));
    EXPECT_TRUE(listener.events.empty());
}

TEST_F(FakeCaptureTest, ThePointerStopsAtAnEdgeWithNoNeighbour) {
    capture.perform(MotionEvent{-5000, 0});
    capture.perform(MotionEvent{1919, 0});  // to the last pixel on the right
    EXPECT_TRUE(listener.modes.empty());
    capture.perform(MotionEvent{1, 0});
    EXPECT_EQ(listener.modes, (std::vector<bool>{true}));
}

TEST_F(FakeCaptureTest, CrossingTheEdgeSendsInputToTheOtherMachineUntilItComesBack) {
    capture.perform(MotionEvent{960, 0});
    capture.perform(KeyEvent{hid::a, true});
    EXPECT_EQ(printed_lines(out), (Lines{"control remote", "captured move_by 960 0", "captured key 4 down"}));
    EXPECT_EQ(listener.entered_at, (Point{0, 540}));
    capture.perform(MotionEvent{-20, 0});
    EXPECT_EQ(printed_lines(out), (Lines{"control local", "captured move_by -20 0"}));
    EXPECT_EQ(listener.events.back(), (InputEvent{KeyEvent{hid::a, false}}));
    // The cursor is back near the edge, so a small push crosses again.
    capture.perform(MotionEvent{20, 0});
    EXPECT_EQ(listener.modes, (std::vector<bool>{true, false, true}));
}

TEST_F(FakeCaptureTest, LosingTheOtherMachineReturnsControl) {
    capture.perform(MotionEvent{960, 0});
    capture.disallow_remote_mode();
    EXPECT_EQ(listener.modes, (std::vector<bool>{true, false}));
    capture.perform(MotionEvent{960, 0});
    EXPECT_EQ(listener.modes.size(), 2u);
}
