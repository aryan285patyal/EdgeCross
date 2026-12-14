// The controlling and the controlled device together, over a connection that
// only exists in the test.
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "edgecross/core/controlled.hpp"
#include "edgecross/core/controller.hpp"
#include "fake_input_sink.hpp"
#include "fake_peer_link.hpp"

using namespace edgecross::core;
using namespace std::chrono_literals;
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

TEST_F(ControlTest, ADeviceThatCannotPlaceItsPointerGetsMovement) {
    ubuntu_monitors.exact_pointer = false;
    connect();
    capture.switch_.on_motion({2999, 1000}, {3009, 1000});
    capture.switch_.on_motion({1500, 1000}, {1600, 1000});
    run();
    EXPECT_EQ(sink.calls, (Calls{"move 3,400", "move by 40,0"}));
    EXPECT_TRUE(contains(windows_reports, "movement amounts"));
}

TEST_F(ControlTest, BothDevicesMonitorsAreReported) {
    connect();
    EXPECT_TRUE(contains(windows_reports, "Monitors of Windows: DISPLAY1 (300 x 200 mm)."));
    EXPECT_TRUE(contains(windows_reports, "Monitors of Ubuntu: DP-1 (500 x 300 mm)."));
}

TEST_F(ControlTest, WithAnUnusableLayoutTheHotkeyStillWorks) {
    ubuntu_monitors.monitors[0].name = "HDMI-1";
    connect();
    EXPECT_TRUE(contains(windows_reports, "Ubuntu has no monitor called \"DP-1\""));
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
    EXPECT_EQ(windows_state, (LinkState{Phase::disconnected, "", false}));
    EXPECT_EQ(ubuntu_state, LinkState{});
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
