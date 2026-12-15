// How a RemoteModeSwitch moves between the machines when it knows the layout.
// remote_mode_test.cpp covers what it does without one.
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <vector>

#include "edgecross/core/remote_mode.hpp"
#include "recording_listener.hpp"

using namespace edgecross::core;
using edgecross::core::testing::RecordingListener;

namespace {

constexpr auto pass = Verdict::pass;
constexpr auto suppress = Verdict::suppress;
constexpr HidUsage x = 0x1B;

// A laptop (10 pixels per mm) with a monitor of the other machine (4 pixels
// per mm) to its right, their top edges level.
class EdgeSwitchTest : public ::testing::Test {
protected:
    EdgeSwitchTest() { sw.allow(layout); }

    // Pushes the pointer past the right edge, 100 mm down.
    Verdict push_right() { return sw.on_motion({2999, 1000}, {3009, 1000}); }
    // In remote mode the real cursor is held, and only the movement counts.
    Verdict move(double dx, double dy) { return sw.on_motion({1500, 1000}, {1500 + dx, 1000 + dy}); }
    void press_hotkey() {
        sw.on_key(hid::left_ctrl, true);
        sw.on_key(hid::left_alt, true);
        sw.on_key(hid::f12, true);
        sw.on_key(hid::f12, false);
        sw.on_key(hid::left_alt, false);
        sw.on_key(hid::left_ctrl, false);
    }
    PositionEvent last_position() const {
        const auto* position = std::get_if<PositionEvent>(&listener.events.back());
        return position != nullptr ? *position : PositionEvent{-1, -1};
    }

    std::shared_ptr<const Layout> layout = std::make_shared<const Layout>(std::vector<PlacedMonitor>{
        {this_device, {"DISPLAY1", {0, 0}, {3000, 2000}, {300, 200}}, {0, 0}},
        {other_device, {"DP-1", {0, 0}, {2000, 1200}, {500, 300}}, {300, 0}}});
    RecordingListener listener;
    RemoteModeSwitch sw{{}, listener};
};

}  // namespace

TEST_F(EdgeSwitchTest, PushingPastASharedEdgeSwitches) {
    EXPECT_EQ(sw.on_motion({2000, 1000}, {2999, 1000}), pass);  // the last pixel is still here
    EXPECT_FALSE(sw.remote());
    EXPECT_EQ(push_right(), suppress);
    EXPECT_TRUE(sw.remote());
    ASSERT_TRUE(listener.entered_at);
    EXPECT_NEAR(listener.entered_at->x, 3.6, 0.01);  // 0.9 mm past the edge
    EXPECT_NEAR(listener.entered_at->y, 400, 0.01);  // 100 mm down
}

TEST_F(EdgeSwitchTest, OtherEdgesDoNothing) {
    EXPECT_EQ(sw.on_motion({0, 1000}, {-10, 1000}), pass);
    EXPECT_EQ(sw.on_motion({1000, 0}, {1000, -10}), pass);
    EXPECT_EQ(sw.on_motion({1000, 1999}, {1000, 2010}), pass);
    EXPECT_FALSE(sw.remote());
}

TEST_F(EdgeSwitchTest, RemoteMotionBecomesExactPositions) {
    push_right();
    EXPECT_EQ(move(100, 50), suppress);  // 10 mm and 5 mm
    ASSERT_EQ(listener.events.size(), 1u);
    EXPECT_NEAR(last_position().x, 43.6, 0.01);
    EXPECT_NEAR(last_position().y, 420, 0.01);
}

TEST_F(EdgeSwitchTest, GoingBackPutsTheCursorWhereItCrossed) {
    push_right();
    move(1000, 200);
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(move(-1100, 0), suppress);
    EXPECT_FALSE(sw.remote());
    ASSERT_TRUE(listener.left_at);
    EXPECT_NEAR(listener.left_at->x, 2909, 0.01);
    EXPECT_NEAR(listener.left_at->y, 1200, 0.01);
}

TEST_F(EdgeSwitchTest, TheOtherEdgesOfTheOtherMachineHoldThePointer) {
    push_right();
    move(100000, -100000);
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(last_position(), (PositionEvent{1999, 0}));
}

TEST_F(EdgeSwitchTest, DeadCornersDoNotSwitch) {
    EXPECT_EQ(sw.on_motion({2999, 10}, {3020, 10}), pass);
    EXPECT_EQ(sw.on_motion({2999, 1990}, {3020, 1990}), pass);
    EXPECT_FALSE(sw.remote());
    sw.on_motion({2999, 25}, {3020, 25});
    EXPECT_TRUE(sw.remote());
}

TEST_F(EdgeSwitchTest, NothingSwitchesWithoutALayoutOrAConnection) {
    sw.allow(nullptr);
    EXPECT_EQ(push_right(), pass);
    sw.allow(layout);
    sw.disallow();
    EXPECT_EQ(push_right(), pass);
    EXPECT_FALSE(sw.remote());
}

TEST_F(EdgeSwitchTest, ALostConnectionBringsTheCursorBackToWhereItWas) {
    push_right();
    sw.on_key(x, true);
    sw.disallow();
    EXPECT_FALSE(sw.remote());
    EXPECT_FALSE(listener.left_at);
    EXPECT_EQ(listener.events.back(), (InputEvent{KeyEvent{x, false}}));
}

TEST_F(EdgeSwitchTest, KeysHeldWhileCrossingToTheOtherMachineStayLocal) {
    EXPECT_EQ(sw.on_key(hid::left_shift, true), pass);
    push_right();
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(sw.on_key(hid::left_shift, true), suppress);
    EXPECT_EQ(sw.on_key(hid::left_shift, false), pass);
    EXPECT_TRUE(listener.events.empty());
}

TEST_F(EdgeSwitchTest, KeysHeldWhileCrossingBackAreReleasedThere) {
    push_right();
    sw.on_key(hid::left_shift, true);
    sw.on_key(x, true);
    listener.events.clear();
    move(-1000, 0);
    EXPECT_FALSE(sw.remote());
    EXPECT_EQ(listener.events, (std::vector<InputEvent>{KeyEvent{x, false}, KeyEvent{hid::left_shift, false}}));
    EXPECT_EQ(sw.on_key(x, false), pass);
}

TEST_F(EdgeSwitchTest, EdgesDoNotSwitchDuringADrag) {
    sw.on_button(MouseButton::left, true);
    EXPECT_EQ(push_right(), pass);
    EXPECT_FALSE(sw.remote());
    sw.on_button(MouseButton::left, false);
    push_right();
    ASSERT_TRUE(sw.remote());

    sw.on_button(MouseButton::left, true);
    move(-1000, 0);
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(last_position().x, 0);
    sw.on_button(MouseButton::left, false);
    move(-10, 0);
    EXPECT_FALSE(sw.remote());
}

TEST_F(EdgeSwitchTest, AButtonHeldWhileAHotkeySwitchesKeepsTheEdgesClosedUntilItIsReleased) {
    sw.on_button(MouseButton::left, true);
    press_hotkey();
    ASSERT_TRUE(sw.remote());
    move(-100000, 0);
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(sw.on_button(MouseButton::left, false), pass);
    move(-10, 0);
    EXPECT_FALSE(sw.remote());
}

TEST_F(EdgeSwitchTest, ScrollLockKeepsThePointerOnThisMachine) {
    EXPECT_EQ(sw.on_key(hid::scroll_lock, true), pass);
    EXPECT_EQ(sw.on_key(hid::scroll_lock, true), pass);  // auto-repeat does not unlock
    EXPECT_EQ(sw.on_key(hid::scroll_lock, false), pass);
    EXPECT_EQ(push_right(), pass);
    EXPECT_FALSE(sw.remote());
    sw.on_key(hid::scroll_lock, true);
    sw.on_key(hid::scroll_lock, false);
    push_right();
    EXPECT_TRUE(sw.remote());
}

TEST_F(EdgeSwitchTest, ScrollLockKeepsThePointerOnTheOtherMachine) {
    push_right();
    EXPECT_EQ(sw.on_key(hid::scroll_lock, true), pass);  // so that the light follows
    EXPECT_EQ(sw.on_key(hid::scroll_lock, false), pass);
    EXPECT_TRUE(listener.events.empty());
    move(-1000, 0);
    EXPECT_TRUE(sw.remote());
    press_hotkey();  // a hotkey is a clear wish, so it still works
    EXPECT_FALSE(sw.remote());
}

TEST_F(EdgeSwitchTest, ScrollLockMayBeOnAtTheStart) {
    sw.set_locked(true);
    push_right();
    EXPECT_FALSE(sw.remote());
}

TEST_F(EdgeSwitchTest, AHotkeyEntersInTheMiddleAndLaterWhereThePointerWas) {
    press_hotkey();
    EXPECT_EQ(listener.entered_at, (Point{1000, 600}));
    move(100, 0);
    const PositionEvent position = last_position();
    press_hotkey();
    EXPECT_FALSE(listener.left_at);  // back to where the cursor was
    press_hotkey();
    EXPECT_EQ(listener.entered_at, (Point{position.x, position.y}));
}

TEST_F(EdgeSwitchTest, ANewLayoutEndsRemoteModeAndForgetsThePointersPlace) {
    push_right();
    sw.allow(layout);
    EXPECT_FALSE(sw.remote());
    press_hotkey();
    EXPECT_EQ(listener.entered_at, (Point{1000, 600}));
}

TEST_F(EdgeSwitchTest, HotkeysCanFollowEachOtherWithoutReleasingTheModifiers) {
    sw.on_key(hid::left_ctrl, true);
    sw.on_key(hid::left_alt, true);
    const auto tap_f12 = [&] {
        EXPECT_EQ(sw.on_key(hid::f12, true), suppress);
        EXPECT_EQ(sw.on_key(hid::f12, false), suppress);
    };
    tap_f12();
    sw.on_key(hid::left_ctrl, false);
    sw.on_key(hid::left_alt, false);
    sw.on_key(hid::left_ctrl, true);  // now held on the other machine
    sw.on_key(hid::left_alt, true);
    tap_f12();
    EXPECT_FALSE(sw.remote());
    tap_f12();
    EXPECT_TRUE(sw.remote());
    sw.on_key(hid::left_ctrl, false);
    sw.on_key(hid::f12, true);  // no longer a hotkey
    EXPECT_TRUE(sw.remote());
}

// Windows thinks its two monitors are next to each other, but on the desk the
// other machine's monitor stands between them.
TEST(EdgeSwitch, AMonitorOfTheOtherMachineCanStandBetweenTwoLocalOnes) {
    RecordingListener listener;
    RemoteModeSwitch sw({}, listener);
    const auto monitor = [](const char* name, double left) {
        return Monitor{name, {left, 0}, {1000, 1000}, {100, 100}};
    };
    sw.allow(std::make_shared<const Layout>(std::vector<PlacedMonitor>{
        {this_device, monitor("DISPLAY1", 0), {0, 0}},
        {other_device, monitor("DP-1", 0), {100, 0}},
        {this_device, monitor("DISPLAY2", 1000), {200, 0}}}));
    EXPECT_EQ(sw.on_motion({990, 500}, {995, 500}), pass);
    EXPECT_EQ(sw.on_motion({995, 500}, {1005, 500}), suppress);
    ASSERT_TRUE(sw.remote());
    sw.on_motion({500, 500}, {1600, 500});
    EXPECT_FALSE(sw.remote());
    ASSERT_TRUE(listener.left_at);
    EXPECT_GE(listener.left_at->x, 1000);  // on DISPLAY2
}

TEST_F(EdgeSwitchTest, KnowsWhereThePointerCouldCross) {
    EXPECT_TRUE(sw.could_cross_at({2999, 1000}));
    EXPECT_FALSE(sw.could_cross_at({1500, 1000}));
    EXPECT_FALSE(sw.could_cross_at({0, 1000}));
    EXPECT_FALSE(sw.could_cross_at({2999, 10}));  // a dead corner
    sw.set_locked(true);
    EXPECT_FALSE(sw.could_cross_at({2999, 1000}));
    sw.set_locked(false);
    push_right();
    EXPECT_FALSE(sw.could_cross_at({2999, 1000}));  // it already did
}

TEST(JumpHotkeys, GoToOneMachineOnly) {
    RecordingListener listener;
    SwitchOptions options;
    options.to_local = Hotkey{true, false, false, false, hid::digit_1};
    options.to_remote = Hotkey{true, false, false, false, hid::digit_1 + 1};
    RemoteModeSwitch sw(options, listener);
    const auto press = [&](HidUsage key) {
        sw.on_key(hid::left_ctrl, true);
        EXPECT_EQ(sw.on_key(key, true), suppress);
        EXPECT_EQ(sw.on_key(key, false), suppress);
        sw.on_key(hid::left_ctrl, false);
    };
    press(hid::digit_1);
    EXPECT_FALSE(sw.remote());
    press(hid::digit_1 + 1);
    EXPECT_TRUE(sw.remote());
    press(hid::digit_1 + 1);
    EXPECT_TRUE(sw.remote());
    press(hid::digit_1);
    EXPECT_FALSE(sw.remote());
    EXPECT_EQ(listener.modes, (std::vector<bool>{true, false}));
}
