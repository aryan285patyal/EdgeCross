// Drives the real hooks with injected input, so it touches the desktop: it
// presses F23/F24 (keys no common app uses), nudges the pointer and the wheel,
// and briefly hides the cursor and holds it at the centre of the primary
// monitor. It runs only when EDGECROSS_INPUT_TESTS=1.
#include "edgecross/platform/windows_capture.hpp"

#include <windows.h>

#include "edgecross/platform/monitors.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace edgecross;
using namespace std::chrono_literals;

namespace {

class RecordingListener : public core::CaptureListener {
public:
    void on_enter_remote_mode(std::optional<core::Point>) override {}
    void on_leave_remote_mode(std::optional<core::Point>) override {}
    void on_lock_changed(bool locked) override {
        const std::lock_guard lock(mutex_);
        locks_.push_back(locked);
    }
    void forward(const core::InputEvent& event) override {
        const std::lock_guard lock(mutex_);
        events_.push_back(event);
    }
    std::vector<core::InputEvent> events() {
        const std::lock_guard lock(mutex_);
        return events_;
    }

    std::vector<bool> locks() {
        const std::lock_guard lock(mutex_);
        return locks_;
    }

private:
    std::mutex mutex_;
    std::vector<bool> locks_;
    std::vector<core::InputEvent> events_;
};

constexpr WORD f23_scancode = 0x6E;
constexpr WORD f24_scancode = 0x76;

void send_key(WORD scancode, bool pressed) {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wScan = scancode;
    input.ki.dwFlags = KEYEVENTF_SCANCODE | (pressed ? 0 : KEYEVENTF_KEYUP);
    ASSERT_EQ(SendInput(1, &input, sizeof(input)), 1u);
}

void tap(WORD scancode) {
    send_key(scancode, true);
    send_key(scancode, false);
}

void send_mouse(DWORD flags, LONG dx, LONG dy, DWORD data) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = dx;
    input.mi.dy = dy;
    input.mi.mouseData = data;
    input.mi.dwFlags = flags;
    ASSERT_EQ(SendInput(1, &input, sizeof(input)), 1u);
}

template <class Condition>
bool eventually(Condition condition) {
    for (auto waited = 0ms; waited < 2000ms; waited += 10ms) {
        if (condition()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return condition();
}

POINT cursor() {
    POINT p{};
    GetCursorPos(&p);
    return p;
}

class WindowsCaptureTest : public ::testing::Test {
protected:
    void SetUp() override {
        char enabled[8] = {};
        if (GetEnvironmentVariableA("EDGECROSS_INPUT_TESTS", enabled, sizeof(enabled)) == 0 ||
            std::string(enabled) != "1") {
            GTEST_SKIP() << "set EDGECROSS_INPUT_TESTS=1 to run tests that inject real input";
        }
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        // Start away from the hold point, so "the cursor comes back" means something.
        SetCursorPos(100, 100);
        if (const POINT p = cursor(); p.x != 100 || p.y != 100) {
            GTEST_SKIP() << "another app confines the cursor (ClipCursor), for example a game or "
                            "a game-streaming client in the foreground";
        }
    }

    // F23 alone switches remote mode, so the test never presses real shortcuts.
    static platform::CaptureOptions test_options() {
        platform::CaptureOptions options;
        options.switching.toggle = core::Hotkey{false, false, false, false, core::hid::f23};
        options.accept_injected = true;
        return options;
    }
};

}  // namespace

TEST_F(WindowsCaptureTest, NormalModeForwardsNothing) {
    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());
    tap(f24_scancode);
    ASSERT_TRUE(eventually([&] { return capture.stats().passed >= 2; }));
    EXPECT_TRUE(listener.events().empty());
    EXPECT_FALSE(capture.remote());
}

TEST_F(WindowsCaptureTest, RemoteModeHoldsTheCursorAndForwardsInput) {
    const POINT start = cursor();
    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());

    tap(f23_scancode);
    ASSERT_TRUE(eventually([&] { return capture.remote(); }));
    const POINT held = cursor();
    EXPECT_EQ(held.x, GetSystemMetrics(SM_CXSCREEN) / 2);
    EXPECT_EQ(held.y, GetSystemMetrics(SM_CYSCREEN) / 2);

    tap(f24_scancode);
    send_mouse(MOUSEEVENTF_MOVE, 10, 0, 0);
    send_mouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA);  // one click away from the user
    ASSERT_TRUE(eventually([&] { return listener.events().size() >= 4; }));

    const auto events = listener.events();
    EXPECT_EQ(events[0], (core::InputEvent{core::KeyEvent{core::hid::f24, true}}));
    EXPECT_EQ(events[1], (core::InputEvent{core::KeyEvent{core::hid::f24, false}}));
    ASSERT_TRUE(std::holds_alternative<core::MotionEvent>(events[2]));
    EXPECT_GT(std::get<core::MotionEvent>(events[2]).dx, 0);  // after acceleration, so not exactly 10
    EXPECT_EQ(std::get<core::MotionEvent>(events[2]).dy, 0);
    EXPECT_EQ(events[3], (core::InputEvent{core::WheelEvent{0, -WHEEL_DELTA}}));

    // The pointer did not move locally.
    EXPECT_EQ(cursor().x, held.x);
    EXPECT_EQ(cursor().y, held.y);

    tap(f23_scancode);
    ASSERT_TRUE(eventually([&] { return !capture.remote(); }));
    EXPECT_EQ(cursor().x, start.x);
    EXPECT_EQ(cursor().y, start.y);
}

TEST_F(WindowsCaptureTest, DestroyingTheCaptureLeavesRemoteMode) {
    const POINT start = cursor();
    {
        RecordingListener listener;
        platform::WindowsCapture capture(listener, test_options());
        capture.enter_remote_mode();
        ASSERT_TRUE(eventually([&] { return capture.remote(); }));
    }
    EXPECT_EQ(cursor().x, start.x);
    EXPECT_EQ(cursor().y, start.y);
}

TEST_F(WindowsCaptureTest, DisallowingRemoteModeLeavesItAndDisablesTheHotkey) {
    const POINT start = cursor();
    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());
    tap(f23_scancode);
    ASSERT_TRUE(eventually([&] { return capture.remote(); }));

    capture.disallow_remote_mode();  // what losing the connection does
    ASSERT_TRUE(eventually([&] { return !capture.remote(); }));
    EXPECT_EQ(cursor().x, start.x);
    EXPECT_EQ(cursor().y, start.y);

    const auto switches = capture.stats().mode_switches;
    tap(f23_scancode);
    tap(f24_scancode);
    ASSERT_TRUE(eventually([&] { return capture.stats().passed >= 2; }));
    EXPECT_EQ(capture.stats().mode_switches, switches);
}

// The other machine's monitor hangs left of the primary one here.
TEST_F(WindowsCaptureTest, PushingPastAnEdgeSwitchesAndComingBackPlacesTheCursor) {
    std::vector<core::PlacedMonitor> placed;
    for (const core::Monitor& monitor : platform::read_monitors()) {
        if (monitor.origin == core::Point{0, 0}) placed.push_back({core::this_device, monitor, {0, 0}});
    }
    ASSERT_EQ(placed.size(), 1u);
    if (MonitorFromPoint({-1, 100}, MONITOR_DEFAULTTONULL) != nullptr) {
        GTEST_SKIP() << "there is a monitor to the left of the primary one";
    }
    const core::Size size = placed[0].monitor.millimetres;
    placed.push_back({core::other_device, {"OTHER", {0, 0}, {1000, 1000}, {500, size.height}}, {-500, 0}});

    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());
    capture.allow_remote_mode(std::make_shared<const core::Layout>(std::move(placed)));
    const LONG y = GetSystemMetrics(SM_CYSCREEN) / 2;
    SetCursorPos(0, y);
    std::this_thread::sleep_for(50ms);

    send_mouse(MOUSEEVENTF_MOVE, -20, 0, 0);
    ASSERT_TRUE(eventually([&] { return capture.remote(); }));
    send_mouse(MOUSEEVENTF_MOVE, -20, 0, 0);
    ASSERT_TRUE(eventually([&] { return !listener.events().empty(); }));
    const auto first = listener.events().front();
    ASSERT_TRUE(std::holds_alternative<core::PositionEvent>(first));
    EXPECT_NEAR(std::get<core::PositionEvent>(first).y, 500, 2);  // halfway down there, too

    for (int i = 0; i < 20 && capture.remote(); ++i) {
        send_mouse(MOUSEEVENTF_MOVE, 20, 0, 0);
        std::this_thread::sleep_for(10ms);
    }
    ASSERT_TRUE(eventually([&] { return !capture.remote(); }));
    EXPECT_LT(cursor().x, 400);
    EXPECT_NEAR(cursor().y, y, 3);
}

TEST_F(WindowsCaptureTest, LockingSwitchesTheScrollLockLightAndAskingTwiceChangesNothing) {
    const auto light = [] {
        BYTE keys[256]{};
        GetKeyState(VK_SCROLL);  // brings this thread's copy of the keyboard up to date
        GetKeyboardState(keys);
        return (keys[VK_SCROLL] & 1) != 0;
    };
    const bool before = light();
    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());
    capture.set_locked(!before);
    capture.set_locked(!before);
    EXPECT_TRUE(eventually([&] { return listener.locks() == std::vector{!before}; }));
    EXPECT_TRUE(eventually([&] { return light() == !before; }));
    capture.set_locked(before);
    EXPECT_TRUE(eventually([&] { return light() == before; }));
}

TEST_F(WindowsCaptureTest, HooksAnswerQuickly) {
    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());
    for (int i = 0; i < 20; ++i) tap(f24_scancode);
    ASSERT_TRUE(eventually([&] { return capture.timing().calls >= 40; }));
    // Windows drops a low-level hook that takes longer than about a second
    // (LowLevelHooksTimeout); stay far below that.
    EXPECT_LT(capture.timing().slowest_microseconds, 10'000u);
}

TEST_F(WindowsCaptureTest, OnlyOneCaptureAtATime) {
    RecordingListener listener;
    platform::WindowsCapture capture(listener, test_options());
    EXPECT_THROW(platform::WindowsCapture(listener, test_options()), std::logic_error);
}
