#include "edgecross/core/remote_mode.hpp"

#include <gtest/gtest.h>

#include <vector>

#include "recording_listener.hpp"

using namespace edgecross::core;
using edgecross::core::testing::RecordingListener;

namespace {

constexpr HidUsage ctrl = hid::left_ctrl;
constexpr HidUsage alt = hid::left_alt;
constexpr HidUsage x = 0x1B;

class RemoteModeTest : public ::testing::Test {
protected:
    // Presses and releases Ctrl+Alt+F12, returning the verdict for each event.
    std::vector<Verdict> press_hotkey() {
        return {sw.on_key(ctrl, true),  sw.on_key(alt, true),  sw.on_key(hid::f12, true),
                sw.on_key(hid::f12, false), sw.on_key(alt, false), sw.on_key(ctrl, false)};
    }

    RecordingListener listener;
    RemoteModeSwitch sw{{}, listener};
};

constexpr auto pass = Verdict::pass;
constexpr auto suppress = Verdict::suppress;

}  // namespace

TEST_F(RemoteModeTest, NormalModePassesEverythingThrough) {
    EXPECT_EQ(sw.on_key(x, true), pass);
    EXPECT_EQ(sw.on_key(x, false), pass);
    EXPECT_EQ(sw.on_button(MouseButton::left, true), pass);
    EXPECT_EQ(sw.on_button(MouseButton::left, false), pass);
    EXPECT_EQ(sw.on_motion({10, 10}, {15, 7}), pass);
    EXPECT_EQ(sw.on_wheel(0, 120), pass);
    EXPECT_TRUE(listener.events.empty());
    EXPECT_FALSE(sw.remote());
}

TEST_F(RemoteModeTest, HotkeyEntersRemoteModeAndIsNeverPassedOrForwarded) {
    // The modifiers pass (they are pressed in normal mode, and released while
    // remote, but were held locally); the F12 down and up are swallowed.
    EXPECT_EQ(press_hotkey(), (std::vector<Verdict>{pass, pass, suppress, suppress, pass, pass}));
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(listener.modes, std::vector<bool>{true});
    EXPECT_TRUE(listener.events.empty());
}

TEST_F(RemoteModeTest, F12AloneOrWithOtherModifiersIsAnOrdinaryKey) {
    EXPECT_EQ(sw.on_key(hid::f12, true), pass);
    EXPECT_EQ(sw.on_key(hid::f12, false), pass);
    sw.on_key(ctrl, true);
    EXPECT_EQ(sw.on_key(hid::f12, true), pass);
    EXPECT_FALSE(sw.remote());
}

TEST_F(RemoteModeTest, RightSideModifiersAlsoWork) {
    sw.on_key(hid::right_ctrl, true);
    sw.on_key(hid::right_alt, true);
    EXPECT_EQ(sw.on_key(hid::f12, true), suppress);
    EXPECT_TRUE(sw.remote());
}

TEST_F(RemoteModeTest, RemoteModeSuppressesAndForwardsInput) {
    press_hotkey();
    EXPECT_EQ(sw.on_key(x, true), suppress);
    EXPECT_EQ(sw.on_key(x, false), suppress);
    EXPECT_EQ(sw.on_button(MouseButton::right, true), suppress);
    EXPECT_EQ(sw.on_button(MouseButton::right, false), suppress);
    EXPECT_EQ(sw.on_motion({10, 10}, {17, 8}), suppress);
    EXPECT_EQ(sw.on_wheel(0, 120), suppress);
    EXPECT_EQ(listener.events, (std::vector<InputEvent>{
                                   KeyEvent{x, true}, KeyEvent{x, false},
                                   ButtonEvent{MouseButton::right, true},
                                   ButtonEvent{MouseButton::right, false},
                                   MotionEvent{7, -2}, WheelEvent{0, 120}}));
}

TEST_F(RemoteModeTest, AutoRepeatOfARemoteKeyIsForwarded) {
    press_hotkey();
    sw.on_key(x, true);
    EXPECT_EQ(sw.on_key(x, true), suppress);
    EXPECT_EQ(listener.events,
              (std::vector<InputEvent>{KeyEvent{x, true}, KeyEvent{x, true}}));
}

TEST_F(RemoteModeTest, KeysHeldBeforeRemoteModeAreReleasedLocally) {
    EXPECT_EQ(sw.on_key(hid::left_shift, true), pass);
    EXPECT_EQ(sw.on_button(MouseButton::left, true), pass);
    sw.enter_remote_mode();
    EXPECT_EQ(sw.on_key(hid::left_shift, true), suppress);  // auto-repeat: not local, not remote
    EXPECT_EQ(sw.on_key(hid::left_shift, false), pass);
    EXPECT_EQ(sw.on_button(MouseButton::left, false), pass);
    EXPECT_TRUE(listener.events.empty());
}

TEST_F(RemoteModeTest, LeavingRemoteModeReleasesWhatIsHeldRemotely) {
    sw.enter_remote_mode();
    sw.on_key(x, true);
    sw.on_button(MouseButton::middle, true);
    listener.events.clear();

    sw.leave_remote_mode();
    EXPECT_EQ(listener.events, (std::vector<InputEvent>{KeyEvent{x, false},
                                                       ButtonEvent{MouseButton::middle, false}}));
    EXPECT_EQ(listener.modes, (std::vector<bool>{true, false}));

    // The physical releases that follow stay local and harmless.
    listener.events.clear();
    EXPECT_EQ(sw.on_key(x, false), pass);
    EXPECT_TRUE(listener.events.empty());
}

TEST_F(RemoteModeTest, HotkeyPressedWhileRemoteLeavesAndReleasesTheRemoteModifiers) {
    press_hotkey();  // enter
    listener.events.clear();
    sw.on_key(ctrl, true);
    sw.on_key(alt, true);
    EXPECT_EQ(sw.on_key(hid::f12, true), suppress);
    EXPECT_FALSE(sw.remote());
    // Ctrl and Alt went down on the remote machine and must come up again there.
    EXPECT_EQ(listener.events, (std::vector<InputEvent>{KeyEvent{ctrl, true}, KeyEvent{alt, true},
                                                       KeyEvent{ctrl, false}, KeyEvent{alt, false}}));
    EXPECT_EQ(sw.on_key(hid::f12, false), suppress);
    EXPECT_EQ(sw.on_key(alt, false), pass);
}

TEST_F(RemoteModeTest, HoldingTheHotkeyTogglesOnlyOnce) {
    sw.on_key(ctrl, true);
    sw.on_key(alt, true);
    sw.on_key(hid::f12, true);
    EXPECT_EQ(sw.on_key(hid::f12, true), suppress);  // auto-repeat
    EXPECT_EQ(sw.on_key(hid::f12, true), suppress);
    EXPECT_TRUE(sw.remote());
    EXPECT_EQ(listener.modes, std::vector<bool>{true});
}

TEST_F(RemoteModeTest, EnterAndLeaveAreIdempotent) {
    sw.leave_remote_mode();
    sw.enter_remote_mode();
    sw.enter_remote_mode();
    sw.leave_remote_mode();
    EXPECT_EQ(listener.modes, (std::vector<bool>{true, false}));
}

TEST_F(RemoteModeTest, StatsCountEventsByKind) {
    sw.on_key(x, true);  // passed
    press_hotkey();       // 4 passed, 2 suppressed, 1 switch
    sw.on_key(hid::a, true);
    sw.on_motion({10, 10}, {11, 11});
    sw.on_motion({10, 10}, {11, 11});
    sw.on_wheel(0, 120);
    sw.on_button(MouseButton::left, true);
    const CaptureStats stats = sw.stats();
    EXPECT_EQ(stats.mode_switches, 1u);
    EXPECT_EQ(stats.passed, 5u);
    EXPECT_EQ(stats.suppressed, 7u);
    EXPECT_EQ(stats.forwarded_keys, 1u);
    EXPECT_EQ(stats.forwarded_buttons, 1u);
    EXPECT_EQ(stats.forwarded_motions, 2u);
    EXPECT_EQ(stats.forwarded_wheels, 1u);
}

TEST_F(RemoteModeTest, TheHotkeyDoesNothingWhileRemoteModeIsNotAllowed) {
    sw.disallow();
    press_hotkey();
    EXPECT_FALSE(sw.remote());
    EXPECT_TRUE(listener.modes.empty());
    EXPECT_EQ(sw.on_key(x, true), pass);
    EXPECT_EQ(sw.on_key(x, false), pass);

    sw.allow(nullptr);
    press_hotkey();
    EXPECT_TRUE(sw.remote());
}

TEST_F(RemoteModeTest, DisallowingRemoteModeLeavesIt) {
    sw.enter_remote_mode();
    sw.on_key(x, true);
    sw.disallow();
    EXPECT_FALSE(sw.remote());
    EXPECT_EQ(listener.events, (std::vector<InputEvent>{KeyEvent{x, true}, KeyEvent{x, false}}));
}

TEST_F(RemoteModeTest, OtherEventsStayLocalInNormalModeAndAreDroppedInRemoteMode) {
    EXPECT_EQ(sw.on_other(), pass);
    sw.enter_remote_mode();
    EXPECT_EQ(sw.on_other(), suppress);
    EXPECT_TRUE(listener.events.empty());
    EXPECT_EQ(sw.stats().passed, 1u);
    EXPECT_EQ(sw.stats().suppressed, 1u);
}

TEST_F(RemoteModeTest, WithoutALayoutASlowerSpeedKeepsTheRestForLater) {
    SwitchOptions slower;
    slower.remote_speed = 0.5;
    sw.set_options(slower);
    sw.enter_remote_mode();
    sw.on_motion({0, 0}, {1, 0});
    EXPECT_TRUE(listener.events.empty());  // half a pixel so far
    sw.on_motion({0, 0}, {3, -4});
    EXPECT_EQ(listener.events, (std::vector<InputEvent>{MotionEvent{2, -2}}));
}

TEST(CaptureStatsDescription, ShowsCountsOnly) {
    CaptureStats stats;
    stats.mode_switches = 2;
    stats.passed = 30;
    stats.suppressed = 12;
    stats.forwarded_keys = 4;
    stats.forwarded_buttons = 1;
    stats.forwarded_motions = 6;
    stats.forwarded_wheels = 1;
    EXPECT_EQ(describe(stats),
              "2 mode switches; 30 passed, 12 suppressed; forwarded 4 key, 1 button, 6 motion, "
              "1 wheel events");
}
