// The controlling and the controlled device together, over a connection that
// only exists in the test.
#include <gtest/gtest.h>

#include <memory>
#include <thread>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "edgecross/core/controlled.hpp"
#include "edgecross/core/controller.hpp"
#include "fake_clipboard.hpp"
#include "fake_input_sink.hpp"
#include "fake_peer_link.hpp"

using namespace edgecross::core;
using namespace std::chrono_literals;
using edgecross::core::testing::FakeClipboard;
using edgecross::core::testing::FakeInputSink;
using edgecross::core::testing::FakePeerLink;
using Calls = std::vector<std::string>;

namespace {

// Stands in for the capture thread: switches modes at once.
class FakeCapture final : public RemoteModeControl {
public:
    explicit FakeCapture(CaptureListener& listener) : switch_({}, listener) {}
    void allow_remote_mode(std::shared_ptr<const Layout> layout) override { switch_.allow(std::move(layout)); }
    void disallow_remote_mode() override { switch_.disallow(); }
    void leave_remote_mode() override { switch_.leave_remote_mode(); }
    void set_locked(bool locked) override { switch_.set_locked(locked); }
    void set_options(const SwitchOptions& options) override { switch_.set_options(options); }

    void press_hotkey() {
        for (bool pressed : {true, false}) {
            switch_.on_key(hid::left_ctrl, pressed);
            switch_.on_key(hid::left_alt, pressed);
            if (pressed) {
                switch_.on_key(hid::f12, true);
                switch_.on_key(hid::f12, false);
            }
        }
    }

    RemoteModeSwitch switch_;
};

DeviceMonitors no_monitors() { return {}; }

class ControlTest : public ::testing::Test {
protected:
    ControlTest() {
        windows_link.emit = [this](LinkEvent event) { controller_inbox.on_link_event(std::move(event)); };
        ubuntu_link.emit = [this](LinkEvent event) { controlled_inbox.push(std::move(event)); };
    }

    void connect() {
        windows_link.connect_to(ubuntu_link, ++connections);
        run();
    }
    // Lets both devices handle everything that is waiting.
    void run() {
        for (int i = 0; i < 5; ++i) {
            controller.run_once(0ms);
            controlled.run_once(0ms);
        }
    }
    static bool contains(const std::vector<std::string>& reports, const std::string& text) {
        for (const auto& report : reports) {
            if (report.find(text) != std::string::npos) return true;
        }
        return false;
    }

    // The Ubuntu monitor is to the right of the Windows one.
    DeviceMonitors windows_monitors{{{"DISPLAY1", {0, 0}, {3000, 2000}, {300, 200}}}, true};
    DeviceMonitors ubuntu_monitors{{{"DP-1", {0, 0}, {2000, 1200}, {500, 300}}}, true};
    const LayoutConfig layout{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {300, 0}}}};

    std::uint64_t connections = 0;
    std::vector<std::string> windows_reports;
    std::vector<std::string> ubuntu_reports;
    LinkState windows_state;
    LinkState ubuntu_state;

    FakePeerLink windows_link;
    ControllerInbox controller_inbox{64};
    FakeCapture capture{controller_inbox};
    Controller controller{DeviceInfo{"Windows", "0.1.0"}, controller_inbox, windows_link, capture,
                          [this] { return windows_monitors; }, layout,
                          [this](const std::string& text) { windows_reports.push_back(text); },
                          [this](const LinkState& state) { windows_state = state; }};

    FakePeerLink ubuntu_link;
    ControlledInbox controlled_inbox{64};
    FakeInputSink sink;
    Controlled controlled{DeviceInfo{"Ubuntu", "0.1.0"}, controlled_inbox, ubuntu_link, sink,
                          [this] { return ubuntu_monitors; },
                          [this](const std::string& text) { ubuntu_reports.push_back(text); },
                          [this](const LinkState& state) { ubuntu_state = state; }};
};

class IgnoreMessages final : public LinkSessionHandler {
    void on_ready(const DeviceInfo&) override {}
    void on_message(const edgecross::v1::StreamMessage&) override {}
    void on_message(const edgecross::v1::DatagramMessage&) override {}
};

}  // namespace

TEST_F(ControlTest, TheHotkeyDoesNothingUntilTheOtherDeviceIsConnected) {
    run();
    capture.press_hotkey();
    EXPECT_FALSE(capture.switch_.remote());
    connect();
    EXPECT_TRUE(contains(windows_reports, "Connected to Ubuntu"));
    EXPECT_TRUE(contains(ubuntu_reports, "Connected to Windows"));
    capture.press_hotkey();
    EXPECT_TRUE(capture.switch_.remote());
}

TEST_F(ControlTest, InputReachesTheOtherDeviceOnlyBetweenHotkeys) {
    connect();
    EXPECT_EQ(capture.switch_.on_key(hid::a, true), Verdict::pass);
    EXPECT_EQ(capture.switch_.on_key(hid::a, false), Verdict::pass);
    capture.press_hotkey();
    capture.switch_.on_motion({1500, 1000}, {1540, 1020});
    capture.switch_.on_key(hid::a, true);
    capture.switch_.on_key(hid::a, false);
    run();
    EXPECT_EQ(sink.calls, (Calls{"move 1000,600", "move 1016,608", "key 0x04 down", "key 0x04 up"}));
    capture.press_hotkey();
    run();
    sink.calls.clear();
    EXPECT_EQ(capture.switch_.on_key(hid::a, true), Verdict::pass);
    run();
    EXPECT_TRUE(sink.calls.empty());
}

TEST_F(ControlTest, PushingPastTheEdgeControlsTheOtherDeviceAndComingBackReleasesEverything) {
    connect();
    capture.switch_.on_motion({2999, 1000}, {3009, 1000});
    run();
    EXPECT_EQ(sink.calls, (Calls{"move 3,400"}));
    EXPECT_TRUE(contains(windows_reports, "Controlling Ubuntu"));
    capture.switch_.on_key(hid::a, true);
    capture.switch_.on_motion({1500, 1000}, {1400, 1000});
    run();
    EXPECT_FALSE(capture.switch_.remote());
    EXPECT_EQ(sink.calls.back(), "key 0x04 up");
    EXPECT_TRUE(contains(windows_reports, "This device has control again"));
}

TEST_F(ControlTest, ANewLayoutIsUsedWithoutConnectingAgain) {
    connect();
    // Ubuntu moves to the left of Windows.
    controller.share_layout({{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {-500, 0}}}}, 5, "Windows"});
    capture.switch_.on_motion({2999, 1000}, {3009, 1000});
    run();
    EXPECT_FALSE(capture.switch_.remote());  // the right edge leads nowhere now
    capture.switch_.on_motion({1, 1000}, {-9, 1000});
    run();
    EXPECT_TRUE(capture.switch_.remote());
}

TEST_F(ControlTest, BothDevicesShareTheirLayoutAndSeeTheOthersMonitors) {
    std::vector<SharedLayout> at_windows;
    std::vector<SharedLayout> at_ubuntu;
    std::vector<std::string> monitors_at_windows;
    std::vector<std::string> monitors_at_ubuntu;
    controller.set_layout_events({[&](const std::string& device, const DeviceMonitors& monitors) {
                                      monitors_at_windows.push_back(device + " " + monitors.monitors.at(0).name);
                                  },
                                  [&](const SharedLayout& layout) { at_windows.push_back(layout); }});
    controlled.set_layout_events({[&](const std::string& device, const DeviceMonitors& monitors) {
                                      monitors_at_ubuntu.push_back(device + " " + monitors.monitors.at(0).name);
                                  },
                                  [&](const SharedLayout& layout) { at_ubuntu.push_back(layout); }});
    const SharedLayout old_one{{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {300, 0}}}}, 1, "Windows"};
    controller.share_layout(old_one);  // before the connection: sent on connecting

    connect();
    EXPECT_EQ(at_ubuntu, std::vector<SharedLayout>{old_one});
    EXPECT_EQ(monitors_at_windows, std::vector<std::string>{"Ubuntu DP-1"});
    EXPECT_EQ(monitors_at_ubuntu, std::vector<std::string>{"Windows DISPLAY1"});

    const SharedLayout edited_on_ubuntu{{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {300, 50}}}}, 2, "Ubuntu"};
    controlled.share_layout(edited_on_ubuntu);
    run();
    EXPECT_EQ(at_windows, std::vector<SharedLayout>{edited_on_ubuntu});
}

// Monitors plugged in or unplugged while connected (issue #13).
class HotPlugTest : public ControlTest {
protected:
    HotPlugTest() {
        controller.check_monitors_every(0ms);
        controlled.check_monitors_every(0ms);
        controller.set_notice_report([this](const Notice& notice) { windows_notices.push_back(notice.details); });
        controlled.set_notice_report([this](const Notice& notice) { ubuntu_notices.push_back(notice.details); });
        // Ubuntu has a second monitor to the right of DP-1.
        ubuntu_monitors.monitors.push_back({"HDMI-1", {2000, 0}, {1920, 1080}, {530, 300}});
        const SharedLayout shared{{{{"Windows", "DISPLAY1", {0, 0}},
                                    {"Ubuntu", "DP-1", {300, 0}},
                                    {"Ubuntu", "HDMI-1", {800, 0}}}},
                                  1,
                                  "Windows"};
        controller.share_layout(shared);
        controlled.share_layout(shared);
        connect();
    }

    // Pushes the pointer onto Ubuntu, then to the right across DP-1 onto HDMI-1.
    void move_onto_hdmi() {
        capture.switch_.on_motion({2999, 1000}, {3009, 1000});
        for (int i = 0; i < 6; ++i) capture.switch_.on_motion({1500, 1000}, {2500, 1000});  // 100 mm each
        run();
    }
    // The x of the last "move x,y" Ubuntu replayed.
    double last_x() const { return std::stod(sink.calls.back().substr(5)); }

    std::vector<std::string> windows_notices;
    std::vector<std::string> ubuntu_notices;
};

TEST_F(HotPlugTest, AnUnpluggedMonitorIsToldAboutOnBothDevices) {
    run();
    EXPECT_TRUE(windows_notices.empty());  // reading the same monitors again is no change
    ubuntu_monitors.monitors.pop_back();
    run();
    const std::string expected =
        "HDMI-1 of Ubuntu was unplugged. The pointer crosses to Ubuntu at the right edge of DISPLAY1.";
    EXPECT_EQ(windows_notices, std::vector<std::string>{expected});
    EXPECT_EQ(ubuntu_notices, std::vector<std::string>{
                                  "HDMI-1 of Ubuntu was unplugged. The pointer crosses to Windows at the left edge of "
                                  "DP-1."});
}

TEST_F(HotPlugTest, ThePointerIsNeverLeftOnAnUnpluggedMonitor) {
    move_onto_hdmi();
    ASSERT_GE(last_x(), 2000);  // on HDMI-1, which starts at pixel 2000
    ubuntu_monitors.monitors.pop_back();
    run();
    EXPECT_TRUE(capture.switch_.remote());
    EXPECT_EQ(sink.calls.back(), "move 1000,600");  // the middle of DP-1
}

TEST_F(HotPlugTest, AMonitorThatComesBackIsInItsPlaceAgain) {
    const Monitor hdmi = ubuntu_monitors.monitors.back();
    ubuntu_monitors.monitors.pop_back();
    run();
    ubuntu_monitors.monitors.push_back(hdmi);
    run();
    ASSERT_EQ(windows_notices.size(), 2u);
    EXPECT_EQ(windows_notices[1],
              "HDMI-1 of Ubuntu is back in its place. The pointer crosses to Ubuntu at the right edge of DISPLAY1.");
    move_onto_hdmi();  // the pointer can reach it again
    EXPECT_GE(last_x(), 2000);
}

TEST_F(HotPlugTest, AChangeOnTheControllingDeviceIsSentToTheOther) {
    std::vector<std::string> at_ubuntu;
    controlled.set_layout_events({[&](const std::string&, const DeviceMonitors& monitors) {
                                      at_ubuntu.push_back(describe(monitors.monitors));
                                  },
                                  [](const SharedLayout&) {}});
    windows_monitors.monitors[0].pixels = {1920, 1280};
    run();
    EXPECT_EQ(at_ubuntu, std::vector<std::string>{"DISPLAY1 (300 x 200 mm)"});
    EXPECT_EQ(windows_notices, std::vector<std::string>{
                                   "DISPLAY1 of Windows now shows 1920 x 1280 pixels. The pointer crosses to Ubuntu "
                                   "at the right edge of DISPLAY1."});
    EXPECT_EQ(ubuntu_notices.size(), 1u);
}

TEST_F(HotPlugTest, MonitorsThatCannotBeReadAreNoChange) {
    ubuntu_monitors.monitors.clear();
    windows_monitors.monitors.clear();
    run();
    EXPECT_TRUE(windows_notices.empty());
    EXPECT_TRUE(ubuntu_notices.empty());
}

TEST_F(ControlTest, EachOtherDeviceHasItsOwnSpeed) {
    controller.set_switching({}, {{"Ubuntu", 2}, {"Laptop", 0.5}});
    connect();
    EXPECT_EQ(capture.switch_.options().remote_speed, 2);
    controller.set_switching({}, {{"Laptop", 0.5}});
    EXPECT_EQ(capture.switch_.options().remote_speed, 1);
}

TEST_F(ControlTest, ADeviceThatCannotPlaceItsPointerGetsMovement) {
    ubuntu_monitors.exact_pointer = false;
    connect();
    capture.switch_.on_motion({2999, 1000}, {3009, 1000});
    capture.switch_.on_motion({1500, 1000}, {1600, 1000});
    run();
    EXPECT_EQ(sink.calls, (Calls{"move 3,400", "move by 40,0"}));
    EXPECT_TRUE(contains(windows_reports, "movement amounts"));
}

TEST_F(ControlTest, BothDevicesMeasureTheRoundTripWhileConnected) {
    EXPECT_EQ(controller.round_trip(), std::nullopt);
    connect();
    run();

    ASSERT_TRUE(controller.round_trip().has_value());
    ASSERT_TRUE(controlled.round_trip().has_value());
    EXPECT_LT(*controller.round_trip(), 1s);

    windows_link.cut();
    run();
    EXPECT_EQ(controller.round_trip(), std::nullopt);
    EXPECT_EQ(controlled.round_trip(), std::nullopt);
}

TEST_F(ControlTest, BothDevicesMonitorsAreReported) {
    connect();
    EXPECT_TRUE(contains(windows_reports, "Monitors of Windows: DISPLAY1 (300 x 200 mm)."));
    EXPECT_TRUE(contains(windows_reports, "Monitors of Ubuntu: DP-1 (500 x 300 mm)."));
}

TEST_F(ControlTest, WithAnUnusableLayoutTheHotkeyStillWorks) {
    ubuntu_monitors.monitors[0].name = "HDMI-1";
    connect();
    EXPECT_TRUE(contains(windows_reports, "The layout does not say where HDMI-1 of Ubuntu is"));
    capture.switch_.on_motion({2999, 1000}, {3009, 1000});
    EXPECT_FALSE(capture.switch_.remote());
    capture.press_hotkey();
    capture.switch_.on_motion({1500, 1000}, {1504, 1002});
    run();
    EXPECT_EQ(sink.calls, (Calls{"move by 4,2"}));
}

TEST_F(ControlTest, MonitorsAreReadAgainForEveryConnection) {
    connect();
    windows_link.cut();
    run();
    ubuntu_monitors.monitors[0].pixels = {4000, 2400};
    connect();
    capture.switch_.on_motion({2999, 1000}, {3009, 1000});
    run();
    EXPECT_EQ(sink.calls, (Calls{"move 7,800"}));
}

TEST_F(ControlTest, SwitchingBackLeavesNothingHeld) {
    connect();
    capture.press_hotkey();
    capture.switch_.on_key(hid::left_shift, true);
    capture.switch_.on_button(MouseButton::left, true);
    run();
    sink.calls.clear();
    capture.press_hotkey();
    run();
    EXPECT_TRUE(contains(sink.calls, "key 0xE1 up"));
    EXPECT_TRUE(contains(sink.calls, "button left up"));
}

TEST_F(ControlTest, ALostConnectionGivesControlBackAndReleasesEverything) {
    connect();
    capture.press_hotkey();
    capture.switch_.on_key(hid::a, true);
    run();
    sink.calls.clear();
    windows_link.cut();
    controller.run_once(0ms);
    EXPECT_FALSE(capture.switch_.remote());
    run();
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
    EXPECT_TRUE(contains(windows_reports, "stopped answering"));
    capture.press_hotkey();
    EXPECT_FALSE(capture.switch_.remote());
}

TEST_F(ControlTest, WorksAgainAfterReconnecting) {
    connect();
    capture.press_hotkey();
    run();
    windows_link.cut();
    run();
    connect();
    sink.calls.clear();
    capture.press_hotkey();
    run();
    EXPECT_TRUE(capture.switch_.remote());
    EXPECT_EQ(sink.calls, (Calls{"move 1000,600"}));
}

TEST_F(ControlTest, EventsFromAnEarlierConnectionAreIgnored) {
    connect();
    capture.press_hotkey();
    run();
    sink.calls.clear();
    controlled_inbox.push({connections - 1, LinkStreamBytes{encode_frame("\xFF\xFF")}});
    run();
    EXPECT_TRUE(capture.switch_.remote());  // an unreadable message would have closed the connection
}

TEST_F(ControlTest, AnIncompatibleDeviceIsRefusedOnBothSides) {
    FakeInputSink other_sink;
    std::vector<std::string> reports;
    Controlled newer(DeviceInfo{"Ubuntu", "9.0.0", link_protocol_version + 1}, controlled_inbox, ubuntu_link,
                     other_sink, no_monitors, [&](const std::string& text) { reports.push_back(text); });
    windows_link.connect_to(ubuntu_link, ++connections);
    for (int i = 0; i < 5; ++i) {
        newer.run_once(0ms);
        controller.run_once(0ms);
    }
    EXPECT_TRUE(contains(reports, "Update EdgeCross on Windows"));
    EXPECT_FALSE(windows_reports.empty());
    EXPECT_FALSE(contains(windows_reports, "Connected to"));
    capture.press_hotkey();
    EXPECT_FALSE(capture.switch_.remote());
}

TEST_F(ControlTest, WhenInputIsLostTheConnectionIsClosedSoNothingStaysStuck) {
    connect();
    capture.press_hotkey();
    capture.switch_.on_key(hid::a, true);
    run();
    for (int i = 0; i < 100; ++i) capture.switch_.on_wheel(0, 1);  // more than fits
    capture.switch_.on_key(hid::a, false);
    run();
    EXPECT_FALSE(capture.switch_.remote());
    EXPECT_EQ(windows_link.closed_with, (std::vector{CloseReason::overloaded}));
    EXPECT_EQ(sink.calls.back(), "key 0x04 up");
}

TEST_F(ControlTest, StoppingTheControllingDeviceReleasesEverything) {
    connect();
    capture.press_hotkey();
    capture.switch_.on_key(hid::a, true);
    run();
    sink.calls.clear();
    controller.stop();
    run();
    EXPECT_FALSE(capture.switch_.remote());
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
}

TEST_F(ControlTest, StoppingTheControlledDeviceGivesControlBack) {
    connect();
    capture.press_hotkey();
    capture.switch_.on_key(hid::a, true);
    run();
    sink.calls.clear();
    controlled.stop(CloseReason::injection_unavailable);
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
    run();
    EXPECT_FALSE(capture.switch_.remote());
    EXPECT_TRUE(contains(windows_reports, "cannot take input"));
}

TEST(Controlled, StopStillClosesTheConnectionWhenInjectionIsBroken) {
    class Broken : public FakeInputSink {
        void key(HidUsage, bool pressed) override {
            if (!pressed) throw std::runtime_error("sharing was stopped");
        }
    } sink;
    FakePeerLink peer;
    FakePeerLink link;
    peer.emit = [](LinkEvent) {};
    ControlledInbox inbox(64);
    link.emit = [&](LinkEvent event) { inbox.push(std::move(event)); };
    Controlled controlled(DeviceInfo{"Ubuntu", "0.1.0"}, inbox, link, sink, no_monitors, [](const std::string&) {});
    peer.connect_to(link, 1);
    IgnoreMessages ignore;
    LinkSession session(DeviceInfo{"Windows", "0.1.0"}, peer, ignore);
    session.start();
    InputSender sender(peer);
    sender.enter(std::nullopt, false);
    sender.send(KeyEvent{hid::a, true});
    controlled.run_once(0ms);
    controlled.stop(CloseReason::injection_unavailable);
    EXPECT_EQ(link.closed_with, (std::vector{CloseReason::injection_unavailable}));
}

// A report that hides repeated messages, like the engine's, must still show
// that a connection is back. It only can if it sees every message itself.
TEST(Controlled, AReportWithAMemorySeesEveryMessage) {
    std::vector<std::string> shown;
    const StatusReport without_repeats = [&shown, last = std::string()](const std::string& text) mutable {
        if (text != last) shown.push_back(text);
        last = text;
    };
    FakePeerLink peer;
    FakePeerLink link;
    ControllerInbox peer_inbox(64);
    peer.emit = [&](LinkEvent event) { peer_inbox.on_link_event(std::move(event)); };
    ControlledInbox inbox(64);
    link.emit = [&](LinkEvent event) { inbox.push(std::move(event)); };
    FakeInputSink sink;
    FakeCapture capture(peer_inbox);
    Controller windows(DeviceInfo{"Windows", "0.1.0"}, peer_inbox, peer, capture, no_monitors, std::nullopt,
                       [](const std::string&) {});
    Controlled ubuntu(DeviceInfo{"Ubuntu", "0.1.0"}, inbox, link, sink, no_monitors, without_repeats);
    for (std::uint64_t connection = 1; connection <= 2; ++connection) {
        peer.connect_to(link, connection);
        for (int i = 0; i < 3; ++i) {
            windows.run_once(0ms);
            ubuntu.run_once(0ms);
        }
        peer.cut();
        ubuntu.run_once(0ms);
    }
    EXPECT_EQ(shown.size(), 4u);  // connected, lost, connected, lost
}

TEST_F(ControlTest, AFailedAttemptIsReported) {
    controller_inbox.on_link_event({7, LinkClosed{std::nullopt, "nothing answers at 10.0.0.2"}});
    run();
    EXPECT_TRUE(contains(windows_reports, "Not connected: nothing answers at 10.0.0.2."));
}

TEST_F(ControlTest, BothDevicesKnowHowTheLinkIsDoing) {
    using Phase = LinkState::Phase;
    EXPECT_EQ(windows_state, LinkState{});  // nothing reported yet
    connect();
    EXPECT_EQ(windows_state, (LinkState{Phase::connected, "Ubuntu", false}));
    EXPECT_EQ(ubuntu_state, (LinkState{Phase::connected, "Windows", false}));
    capture.press_hotkey();
    run();
    EXPECT_EQ(windows_state.phase, Phase::controlling);
    EXPECT_EQ(ubuntu_state.phase, Phase::controlled);
    capture.press_hotkey();
    run();
    EXPECT_EQ(windows_state.phase, Phase::connected);
    EXPECT_EQ(ubuntu_state.phase, Phase::connected);
    capture.press_hotkey();
    run();
    windows_link.close(CloseReason::normal);
    run();
    // The transport closed under the Controller, which therefore saw a lost connection.
    EXPECT_EQ(windows_state.phase, Phase::disconnected);
    EXPECT_EQ(windows_state.peer, "");
    EXPECT_EQ(windows_state.locked, false);
    EXPECT_EQ(ubuntu_state, LinkState{});  // Ubuntu was told it was on purpose
}

TEST_F(ControlTest, BothDevicesCanLockThePointerAndSeeTheLock) {
    connect();
    controller.set_locked(true);
    run();
    EXPECT_TRUE(capture.switch_.locked());
    EXPECT_EQ(windows_state.locked, true);
    EXPECT_EQ(ubuntu_state.locked, true);
    controlled.request_lock(false);
    run();
    EXPECT_FALSE(capture.switch_.locked());
    EXPECT_EQ(windows_state.locked, false);
    EXPECT_EQ(ubuntu_state.locked, false);
    controlled.request_lock(true);
    run();
    EXPECT_TRUE(capture.switch_.locked());
    EXPECT_EQ(ubuntu_state.locked, true);
}

TEST_F(ControlTest, ALockFromBeforeTheConnectionIsKnownOnBothDevices) {
    capture.switch_.on_key(hid::scroll_lock, true);
    capture.switch_.on_key(hid::scroll_lock, false);
    run();
    EXPECT_EQ(windows_state.locked, true);
    connect();
    EXPECT_EQ(windows_state.locked, true);
    EXPECT_EQ(ubuntu_state.locked, true);
}

TEST_F(ControlTest, AskingForALockWithoutAConnectionDoesNothing) {
    controlled.request_lock(true);
    run();
    EXPECT_FALSE(capture.switch_.locked());
}

// ---------- Problems on both devices (issue #9) ----------

TEST_F(ControlTest, ALostConnectionIsAProblemOnBothDevices) {
    connect();
    EXPECT_FALSE(windows_state.problem);
    windows_link.cut();
    run();
    ASSERT_TRUE(windows_state.problem);
    EXPECT_EQ(windows_state.problem->kind, ProblemKind::connection_lost);
    EXPECT_EQ(windows_state.problem->title, "The connection to Ubuntu was lost");
    ASSERT_TRUE(ubuntu_state.problem);
    EXPECT_EQ(ubuntu_state.problem->kind, ProblemKind::connection_lost);
    connect();
    EXPECT_FALSE(windows_state.problem);
    EXPECT_FALSE(ubuntu_state.problem);
}

TEST_F(ControlTest, AFailedAttemptIsNoProblemYet) {
    controller_inbox.on_link_event({7, LinkClosed{std::nullopt, "nothing answers at 10.0.0.2"}});
    run();
    EXPECT_FALSE(windows_state.problem);
}

TEST_F(ControlTest, AnOtherDeviceThatRefusesThisOneIsAProblem) {
    LinkClosed refused{std::nullopt, "the other device is not paired with this one"};
    refused.refused = true;
    controller_inbox.on_link_event({7, refused});
    run();
    ASSERT_TRUE(windows_state.problem);
    EXPECT_EQ(windows_state.problem->kind, ProblemKind::not_paired);
}

TEST_F(ControlTest, QuittingOnPurposeIsNoProblem) {
    connect();
    controller.stop();
    run();
    EXPECT_FALSE(windows_state.problem);
    EXPECT_FALSE(ubuntu_state.problem);
}

TEST_F(ControlTest, TheControlledDeviceTellsWhyItCannotTakeInput) {
    connect();
    capture.press_hotkey();
    capture.switch_.on_key(hid::a, true);
    run();
    sink.calls.clear();
    controlled.fail(ProblemKind::remote_control_stopped);
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
    run();
    EXPECT_FALSE(capture.switch_.remote());
    ASSERT_TRUE(windows_state.problem);
    EXPECT_EQ(*windows_state.problem, problem_there(ProblemKind::remote_control_stopped, "Ubuntu"));
    EXPECT_EQ(windows_state.phase, LinkState::Phase::connected);  // still connected, to ask again
    ASSERT_TRUE(ubuntu_state.problem);
    EXPECT_EQ(*ubuntu_state.problem, problem_here(ProblemKind::remote_control_stopped, "Windows"));
    // Input can no longer reach the sink.
    capture.press_hotkey();
    capture.switch_.on_key(hid::space, true);
    run();
    EXPECT_FALSE(capture.switch_.remote());
    EXPECT_EQ(sink.calls, (Calls{"key 0x04 up"}));
}

TEST_F(ControlTest, AProblemBeforeTheConnectionIsToldOnConnecting) {
    controlled.fail(ProblemKind::remote_control_denied);
    connect();
    ASSERT_TRUE(windows_state.problem);
    EXPECT_EQ(windows_state.problem->kind, ProblemKind::remote_control_denied);
    EXPECT_TRUE(windows_state.problem->on_other_device);
    capture.press_hotkey();
    EXPECT_FALSE(capture.switch_.remote());  // no monitors came, so there is nothing to control
}

TEST_F(ControlTest, TheOtherDeviceCanAskToTryAgain) {
    controlled.fail(ProblemKind::remote_control_denied);
    connect();
    EXPECT_FALSE(controlled.take_try_again());
    controller.ask_peer_to_try_again();
    run();
    EXPECT_TRUE(controlled.take_try_again());
    EXPECT_FALSE(controlled.take_try_again());  // only once
}

TEST_F(ControlTest, TryAgainMeansNothingWithoutAProblem) {
    connect();
    controller.ask_peer_to_try_again();
    run();
    EXPECT_FALSE(controlled.take_try_again());
}

TEST_F(ControlTest, BlockedCaptureIsShownOnBothDevicesUntilItIsOver) {
    connect();
    controller.set_capture_blocked(true);
    run();
    ASSERT_TRUE(windows_state.problem);
    EXPECT_EQ(*windows_state.problem, problem_here(ProblemKind::capture_blocked, "Ubuntu"));
    ASSERT_TRUE(ubuntu_state.problem);
    EXPECT_EQ(*ubuntu_state.problem, problem_there(ProblemKind::capture_blocked, "Windows"));
    controller.set_capture_blocked(false);
    run();
    EXPECT_FALSE(windows_state.problem);
    EXPECT_FALSE(ubuntu_state.problem);
}

TEST_F(ControlTest, BlockedCaptureIsToldOnConnectingAndForgottenWithTheConnection) {
    controller.set_capture_blocked(true);
    connect();
    ASSERT_TRUE(ubuntu_state.problem);
    EXPECT_EQ(ubuntu_state.problem->kind, ProblemKind::capture_blocked);
    controller.stop();
    run();
    EXPECT_FALSE(ubuntu_state.problem);  // only Windows could say when it is over
}

TEST(ControlVersions, BothDevicesNameTheOneToUpdate) {
    FakePeerLink old_link;
    FakePeerLink new_link;
    ControllerInbox old_inbox(64);
    ControlledInbox new_inbox(64);
    old_link.emit = [&](LinkEvent event) { old_inbox.on_link_event(std::move(event)); };
    new_link.emit = [&](LinkEvent event) { new_inbox.push(std::move(event)); };
    FakeCapture capture(old_inbox);
    FakeInputSink sink;
    LinkState old_state;
    LinkState new_state;
    Controller windows(DeviceInfo{"Windows", "0.1.0", 1}, old_inbox, old_link, capture, no_monitors, std::nullopt,
                       [](const std::string&) {}, [&](const LinkState& state) { old_state = state; });
    Controlled ubuntu(DeviceInfo{"Ubuntu", "0.2.0", 2}, new_inbox, new_link, sink, no_monitors,
                      [](const std::string&) {}, [&](const LinkState& state) { new_state = state; });
    old_link.connect_to(new_link, 1);
    for (int i = 0; i < 5; ++i) {
        windows.run_once(0ms);
        ubuntu.run_once(0ms);
    }
    ASSERT_TRUE(old_state.problem);
    EXPECT_EQ(old_state.problem->title, "Update EdgeCross on this PC");
    ASSERT_TRUE(new_state.problem);
    EXPECT_EQ(new_state.problem->title, "Update EdgeCross on Windows");
}

// ---------- The shared clipboard (issue #37) ----------

namespace {

class ClipboardTest : public ControlTest {
protected:
    ClipboardTest() {
        controller.set_clipboard(&windows_clipboard);
        controlled.set_clipboard(&ubuntu_clipboard);
        controller.set_notice_report([this](const Notice& notice) { windows_notices.push_back(notice); });
        controlled.set_notice_report([this](const Notice& notice) { ubuntu_notices.push_back(notice); });
        connect();
    }
    // Moves the cursor to the other device or back.
    void switch_device() {
        capture.press_hotkey();
        run();
    }
    static ClipboardContent text(const std::string& value) { return {{{std::string(text_mime_type), value}}}; }

    FakeClipboard windows_clipboard;
    FakeClipboard ubuntu_clipboard;
    std::vector<Notice> windows_notices;
    std::vector<Notice> ubuntu_notices;
};

}  // namespace

TEST_F(ClipboardTest, TheClipboardMovesWithTheCursorBothWays) {
    windows_clipboard.copy_text("from Windows");
    switch_device();
    EXPECT_EQ(ubuntu_clipboard.writes, std::vector{text("from Windows")});
    ubuntu_clipboard.copy_text("from Ubuntu");
    switch_device();
    EXPECT_EQ(windows_clipboard.writes, std::vector{text("from Ubuntu")});
}

TEST_F(ClipboardTest, OnlyWhatChangedSinceTheLastSwitchIsSent) {
    windows_clipboard.copy_text("once");
    switch_device();
    switch_device();  // Ubuntu copied nothing
    switch_device();
    EXPECT_EQ(ubuntu_clipboard.writes.size(), 1u);
    EXPECT_TRUE(windows_clipboard.writes.empty());
    EXPECT_EQ(windows_clipboard.reads, 1);
}

TEST_F(ClipboardTest, WhatArrivedIsNotSentBack) {
    windows_clipboard.copy_text("same");
    switch_device();
    ubuntu_clipboard.copy_text("same");  // copied again there: nothing new
    switch_device();
    EXPECT_TRUE(windows_clipboard.writes.empty());
}

TEST_F(ClipboardTest, ImagesAndTextTravelTogether) {
    const ClipboardContent both{{{std::string(text_mime_type), "caption"}, {std::string(png_mime_type), "\x89PNG"}}};
    windows_clipboard.copy({both});
    switch_device();
    EXPECT_EQ(ubuntu_clipboard.writes, std::vector{both});
}

TEST_F(ClipboardTest, SensitiveEmptyAndTooLargeContentIsNotSent) {
    windows_clipboard.copy({text("password"), true});
    switch_device();
    switch_device();
    windows_clipboard.copy({});
    switch_device();
    switch_device();
    windows_clipboard.copy({{}, false, true});
    switch_device();
    EXPECT_TRUE(ubuntu_clipboard.writes.empty());
}

TEST_F(ClipboardTest, ContentTooLargeIsToldOnceForEachCopy) {
    windows_clipboard.copy({{}, false, true});
    switch_device();
    switch_device();
    switch_device();
    ASSERT_EQ(windows_notices.size(), 1u);
    EXPECT_EQ(windows_notices[0].title, "Clipboard not shared");
    windows_clipboard.copy({{}, false, true});
    switch_device();
    switch_device();
    EXPECT_EQ(windows_notices.size(), 2u);
}

TEST_F(ClipboardTest, TurnedOffNothingIsSentOrTaken) {
    controller.set_clipboard_sharing(false);
    windows_clipboard.copy_text("private");
    switch_device();
    EXPECT_TRUE(ubuntu_clipboard.writes.empty());
    ubuntu_clipboard.copy_text("from Ubuntu");
    switch_device();
    EXPECT_TRUE(windows_clipboard.writes.empty());
    controller.set_clipboard_sharing(true);
    switch_device();
    EXPECT_EQ(ubuntu_clipboard.writes, std::vector{text("private")});
}

TEST_F(ClipboardTest, ANewConnectionSendsTheClipboardAgain) {
    windows_clipboard.copy_text("before");
    switch_device();
    switch_device();
    windows_link.cut();
    run();
    connect();
    switch_device();
    EXPECT_EQ(ubuntu_clipboard.writes, (std::vector{text("before"), text("before")}));
}

TEST_F(ClipboardTest, ADeviceWithoutAClipboardSharesNothingButStillWorks) {
    controlled.set_clipboard(nullptr);
    windows_clipboard.copy_text("nobody takes it");
    switch_device();
    EXPECT_TRUE(ubuntu_clipboard.writes.empty());
    EXPECT_TRUE(capture.switch_.remote());
}

TEST_F(ClipboardTest, ACopyThatCouldNotBeSentIsSentAtTheNextSwitch) {
    windows_link.refuse_bulk = true;
    windows_clipboard.copy_text("later");
    switch_device();
    switch_device();
    EXPECT_TRUE(ubuntu_clipboard.writes.empty());
    windows_link.refuse_bulk = false;
    switch_device();
    EXPECT_EQ(ubuntu_clipboard.writes, std::vector{text("later")});
}

TEST_F(ClipboardTest, ContentTooLargeIsNotToldAgainAfterReconnecting) {
    windows_clipboard.copy({{}, false, true});
    switch_device();
    switch_device();
    windows_link.cut();
    run();
    connect();
    switch_device();
    EXPECT_EQ(windows_notices.size(), 1u);
}

TEST_F(ClipboardTest, AClipboardThatCanBeReadAnywhereIsReadWithoutHoldingUpTheInput) {
    windows_clipboard.any_thread = true;
    std::promise<void> may_read;
    std::shared_future<void> gate = may_read.get_future().share();
    windows_clipboard.before_read = [gate] { gate.wait(); };
    windows_clipboard.copy_text("slow");
    switch_device();
    // The input arrives while the clipboard is still being read.
    capture.switch_.on_key(hid::a, true);
    run();
    EXPECT_EQ(sink.calls.back(), "key 0x04 down");
    EXPECT_TRUE(ubuntu_clipboard.writes.empty());
    may_read.set_value();
    for (int i = 0; i < 200 && ubuntu_clipboard.writes.empty(); ++i) {
        std::this_thread::sleep_for(5ms);
        run();
    }
    EXPECT_EQ(ubuntu_clipboard.writes, std::vector{text("slow")});
}

TEST_F(ClipboardTest, AReadThatIsOvertakenByTheOtherDevicesClipboardIsDropped) {
    windows_clipboard.any_thread = true;
    std::promise<void> may_read;
    std::shared_future<void> gate = may_read.get_future().share();
    windows_clipboard.before_read = [gate] { gate.wait(); };
    windows_clipboard.copy_text("old");
    switch_device();
    ubuntu_clipboard.copy_text("new");
    switch_device();  // back: Ubuntu's copy arrives while the old one is read
    may_read.set_value();
    for (int i = 0; i < 20; ++i) {
        std::this_thread::sleep_for(5ms);
        run();
    }
    EXPECT_TRUE(ubuntu_clipboard.writes.empty());
    EXPECT_EQ(windows_clipboard.writes, std::vector{text("new")});
}

TEST(ClipboardSync, TakesOnlyTheSharedFormatsOnceEach) {
    FakeClipboard clipboard;
    ClipboardSync sync;
    sync.set_clipboard(&clipboard);
    edgecross::v1::Clipboard message;
    for (const char* type : {"text/html", "text/plain;charset=utf-8", "text/plain;charset=utf-8", "image/png"}) {
        auto& item = *message.add_items();
        item.set_mime_type(type);
        item.set_data(type);
    }
    sync.receive(message);
    ASSERT_EQ(clipboard.writes.size(), 1u);
    EXPECT_EQ(clipboard.writes[0], (ClipboardContent{{{std::string(text_mime_type), "text/plain;charset=utf-8"},
                                                     {std::string(png_mime_type), "image/png"}}}));
    edgecross::v1::Clipboard only_html;
    only_html.add_items()->set_mime_type("text/html");
    sync.receive(only_html);
    EXPECT_EQ(clipboard.writes.size(), 1u);
}

TEST(ClipboardSync, RefusesContentOverTheLimit) {
    FakeClipboard clipboard;
    ClipboardSync sync;
    sync.set_clipboard(&clipboard);
    edgecross::v1::Clipboard message;
    for (const char* type : {"text/plain;charset=utf-8", "image/png"}) {
        auto& item = *message.add_items();
        item.set_mime_type(type);
        item.set_data(std::string(max_clipboard_bytes / 2 + 1, 'x'));
    }
    sync.receive(message);
    EXPECT_TRUE(clipboard.writes.empty());
}
