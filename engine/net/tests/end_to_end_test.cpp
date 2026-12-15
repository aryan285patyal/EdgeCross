// The controlling and the controlled device over real QUIC on this machine,
// with a fake capture and a fake desktop at the two ends.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "edgecross/core/controlled.hpp"
#include "edgecross/core/controller.hpp"
#include "edgecross/net/quic_link.hpp"
#include "fake_input_sink.hpp"
#include "test_link.hpp"
#include "udp_relay.hpp"

using namespace edgecross;
using namespace edgecross::core;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using edgecross::net::QuicLink;
using edgecross::net::testing::free_udp_port;
using edgecross::net::testing::test_config;
using edgecross::net::testing::UdpRelay;

namespace {

// Remembers calls for the test's thread, and when the last one came.
class Desktop final : public InputSink {
public:
    void move_to(double x, double y) override {
        record([&] { recorder_.move_to(x, y); });
    }
    void move_by(double dx, double dy) override {
        record([&] { recorder_.move_by(dx, dy); });
    }
    void button(MouseButton button, bool pressed) override {
        record([&] { recorder_.button(button, pressed); });
    }
    void scroll(int dx, int dy) override {
        record([&] { recorder_.scroll(dx, dy); });
    }
    void key(HidUsage usage, bool pressed) override {
        record([&] { recorder_.key(usage, pressed); });
    }

    bool wait_for(const std::string& call, std::chrono::milliseconds timeout = 5s) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, timeout, [&] {
            return std::find(recorder_.calls.begin(), recorder_.calls.end(), call) != recorder_.calls.end();
        });
    }
    void clear() {
        const std::lock_guard lock(mutex_);
        recorder_.calls.clear();
    }

private:
    template <class Call>
    void record(Call call) {
        {
            const std::lock_guard lock(mutex_);
            call();
        }
        changed_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    core::testing::FakeInputSink recorder_;
};

class Capture final : public RemoteModeControl {
public:
    void allow_remote_mode(std::shared_ptr<const Layout> layout) override {
        has_layout.store(layout != nullptr);
        allowed_.store(true);
    }
    void disallow_remote_mode() override { allowed_.store(false); }
    void leave_remote_mode() override { allowed_.store(false); }
    void set_locked(bool) override {}
    void set_options(const SwitchOptions&) override {}
    bool wait_until_allowed(bool allowed, std::chrono::milliseconds timeout = 5s) const {
        const auto deadline = Clock::now() + timeout;
        while (allowed_.load() != allowed) {
            if (Clock::now() > deadline) return false;
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    std::atomic<bool> has_layout{false};

private:
    std::atomic<bool> allowed_{true};
};

class EndToEndTest : public ::testing::Test {
protected:
    EndToEndTest() {
        ubuntu_thread_ = std::thread([this] {
            while (!stop_.load()) controlled.run_once(10ms);
            controlled.stop(CloseReason::normal);
        });
        windows_link.connect();
        windows_thread_ = std::thread([this] {
            while (!stop_.load()) controller.run_once(10ms);
            controller.stop();
        });
    }
    ~EndToEndTest() override {
        stop_.store(true);
        windows_thread_.join();
        ubuntu_thread_.join();
    }

    const std::uint16_t port = free_udp_port();

    Desktop desktop;
    ControlledInbox controlled_inbox{controlled_inbox_capacity};
    QuicLink ubuntu_link{test_config("ubuntu", "windows", ListenOn{port}),
                         [this](LinkEvent event) { controlled_inbox.push(std::move(event)); }};
    Controlled controlled{DeviceInfo{"Ubuntu", "0"}, controlled_inbox, ubuntu_link, desktop,
                          [] { return DeviceMonitors{{{"DP-1", {0, 0}, {2000, 1200}, {500, 300}}}, true}; },
                          [](const std::string&) {}};

    UdpRelay network{port};

    Capture capture;
    ControllerInbox input;
    QuicLink windows_link{test_config("windows", "ubuntu", ConnectTo{"127.0.0.1", network.port()}),
                          [this](LinkEvent event) { input.on_link_event(std::move(event)); }};
    Controller controller{DeviceInfo{"Windows", "0"}, input, windows_link, capture,
                          [] { return DeviceMonitors{{{"DISPLAY1", {0, 0}, {3000, 2000}, {300, 200}}}, false}; },
                          LayoutConfig{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {300, 0}}}},
                          [](const std::string&) {}};

private:
    std::atomic<bool> stop_{false};
    std::thread ubuntu_thread_;
    std::thread windows_thread_;
};

}  // namespace

TEST_F(EndToEndTest, InputArrivesAndSwitchingBackReleasesHeldKeys) {
    ASSERT_TRUE(capture.wait_until_allowed(true));
    input.on_enter_remote_mode(std::nullopt);
    input.forward(MotionEvent{12, -7});
    EXPECT_TRUE(desktop.wait_for("move by 12,-7"));
    input.forward(KeyEvent{hid::a, true});
    input.forward(WheelEvent{0, 15});
    input.forward(ButtonEvent{MouseButton::left, true});
    EXPECT_TRUE(desktop.wait_for("key 0x04 down"));
    EXPECT_TRUE(desktop.wait_for("scroll 0,15"));
    EXPECT_TRUE(desktop.wait_for("button left down"));
    input.on_leave_remote_mode(std::nullopt);
    EXPECT_TRUE(desktop.wait_for("key 0x04 up"));
    EXPECT_TRUE(desktop.wait_for("button left up"));
}

TEST_F(EndToEndTest, BothDevicesMonitorsMakeTheLayoutAndPositionsArriveExactly) {
    ASSERT_TRUE(capture.wait_until_allowed(true));
    EXPECT_TRUE(capture.has_layout.load());
    input.on_enter_remote_mode(Point{3, 400});
    input.forward(PositionEvent{250, 410});
    EXPECT_TRUE(desktop.wait_for("move 3,400"));
    EXPECT_TRUE(desktop.wait_for("move 250,410"));
}

TEST_F(EndToEndTest, APulledCableReturnsControlAndReleasesHeldKeys) {
    ASSERT_TRUE(capture.wait_until_allowed(true));
    input.on_enter_remote_mode(std::nullopt);
    input.forward(KeyEvent{hid::a, true});
    ASSERT_TRUE(desktop.wait_for("key 0x04 down"));

    network.cut();
    const auto start = Clock::now();
    EXPECT_TRUE(capture.wait_until_allowed(false, 2s));
    std::cout << "control returned after "
              << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count() << " ms\n";
    EXPECT_TRUE(desktop.wait_for("key 0x04 up", 2s));
}

// The engine's own share of the delay; the network adds its own. The limit is
// generous because CI machines are slow: a real PC needs well under 1 ms.
TEST_F(EndToEndTest, InputArrivesWithoutNoticeableDelay) {
    ASSERT_TRUE(capture.wait_until_allowed(true));
    input.on_enter_remote_mode(std::nullopt);

    for (const bool motion : {true, false}) {
        std::vector<double> delays;
        for (int i = 0; i < 200; ++i) {
            desktop.clear();
            const bool pressed = i % 2 == 0;
            const auto start = Clock::now();
            if (motion) {
                input.forward(MotionEvent{1, 0});
            } else {
                input.forward(KeyEvent{hid::a, pressed});
            }
            ASSERT_TRUE(desktop.wait_for(motion ? "move by 1,0" : pressed ? "key 0x04 down" : "key 0x04 up"));
            delays.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
            std::this_thread::sleep_for(2ms);
        }
        std::sort(delays.begin(), delays.end());
        std::cout << (motion ? "motion" : "keys") << ": median " << delays[100] << " ms, 95% within "
                  << delays[190] << " ms\n";
        EXPECT_LT(delays[100], 20.0);
    }
}
