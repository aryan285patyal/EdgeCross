#include "edgecross/platform/windows_capture.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <future>
#include <iterator>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "edgecross/core/input_watch.hpp"
#include "edgecross/core/scancode.hpp"
#include "edgecross/platform/elevation.hpp"
#include "physical_pixels.hpp"
#include "warp_filter.hpp"

namespace edgecross::platform {

namespace {

using core::Verdict;

// Thread messages for the hook thread.
constexpr UINT run_tasks_message = WM_APP + 1;     // see Impl::post()
constexpr UINT apply_cursor_message = WM_APP + 2;  // hide/hold or restore the cursor

constexpr UINT watch_input_milliseconds = 250;

// OCR_HELP is missing from the SDK's OCR_* list.
constexpr DWORD ocr_help = 32651;

// The system cursors replaced by a blank one in remote mode.
constexpr DWORD cursor_ids[] = {OCR_NORMAL,  OCR_IBEAM,  OCR_WAIT,   OCR_CROSS, OCR_UP,
                                OCR_SIZENWSE, OCR_SIZENESW, OCR_SIZEWE, OCR_SIZENS, OCR_SIZEALL,
                                OCR_NO,      OCR_HAND,   OCR_APPSTARTING, ocr_help};

void hide_system_cursors() {
    BYTE and_mask[32 * 32 / 8];
    BYTE xor_mask[32 * 32 / 8];
    std::fill(std::begin(and_mask), std::end(and_mask), BYTE{0xFF});  // keep the screen
    std::fill(std::begin(xor_mask), std::end(xor_mask), BYTE{0x00});  // draw nothing
    for (DWORD id : cursor_ids) {
        // SetSystemCursor takes ownership of (and destroys) the cursor, so make one per id.
        if (HCURSOR blank = CreateCursor(GetModuleHandleW(nullptr), 0, 0, 32, 32, and_mask, xor_mask)) {
            if (!SetSystemCursor(blank, id)) DestroyCursor(blank);
        }
    }
}

// Reloads the user's cursor scheme from the registry.
void restore_system_cursors() { SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0); }

POINT primary_monitor_centre() {
    return {GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2};
}

core::Point to_point(POINT p) { return {static_cast<double>(p.x), static_cast<double>(p.y)}; }

std::optional<core::HidUsage> key_usage(const KBDLLHOOKSTRUCT& key) {
    auto scancode = static_cast<std::uint16_t>(key.scanCode);
    bool extended = (key.flags & LLKHF_EXTENDED) != 0;
    if (scancode == 0) {  // some devices and remote tools send only a virtual key
        const UINT mapped = MapVirtualKeyW(key.vkCode, MAPVK_VK_TO_VSC_EX);
        if ((mapped & 0xFF00) == 0xE100) return core::hid::pause;  // E1 1D: the only E1 key
        scancode = static_cast<std::uint16_t>(mapped & 0xFF);
        extended = (mapped & 0xFF00) == 0xE000;
    }
    return core::hid_usage_from_scancode(scancode, extended);
}

// Marks the key presses that only change Scroll Lock's light.
constexpr ULONG_PTR light_only = 0x45434C4B;

void switch_scroll_lock_light() {
    INPUT inputs[2]{};
    for (INPUT& input : inputs) {
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = VK_SCROLL;
        input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_SCROLL, MAPVK_VK_TO_VSC));
        input.ki.dwExtraInfo = light_only;
    }
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

std::uint64_t now_ticks() {
    LARGE_INTEGER ticks;
    QueryPerformanceCounter(&ticks);
    return static_cast<std::uint64_t>(ticks.QuadPart);
}

std::uint64_t ticks_per_second() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return static_cast<std::uint64_t>(frequency.QuadPart);
}

}  // namespace

struct WindowsCapture::Impl final : core::CaptureListener {
    Impl(core::CaptureListener& listener, CaptureOptions options)
        : listener_(listener), options_(options), switch_(options.switching, *this) {}

    // Runs `task` on the hook thread, soon and in order.
    void post(std::function<void()> task) {
        {
            const std::lock_guard lock(tasks_mutex_);
            tasks_.push_back(std::move(task));
        }
        PostThreadMessageW(thread_id_, run_tasks_message, 0, 0);
    }

    // ---- hook thread ----

    void run_tasks() {
        std::vector<std::function<void()>> tasks;
        {
            const std::lock_guard lock(tasks_mutex_);
            tasks.swap(tasks_);
        }
        for (const auto& task : tasks) task();
    }

    void run(std::promise<DWORD> ready) {
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the message queue
        thread_id_ = GetCurrentThreadId();

        HINSTANCE module = GetModuleHandleW(nullptr);
        HHOOK keyboard = SetWindowsHookExW(WH_KEYBOARD_LL, &keyboard_proc, module, 0);
        HHOOK mouse = keyboard != nullptr ? SetWindowsHookExW(WH_MOUSE_LL, &mouse_proc, module, 0) : nullptr;
        if (keyboard == nullptr || mouse == nullptr) {
            const DWORD error = GetLastError();
            if (keyboard != nullptr) UnhookWindowsHookEx(keyboard);
            ready.set_value(error != 0 ? error : ERROR_HOOK_NOT_INSTALLED);
            return;
        }
        switch_.set_locked((GetKeyState(VK_SCROLL) & 1) != 0);
        const UINT_PTR watch_timer = SetTimer(nullptr, 0, watch_input_milliseconds, nullptr);
        ready.set_value(0);

        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == run_tasks_message) run_tasks();
            if (msg.message == apply_cursor_message) apply_cursor_mode();
            if (msg.message == WM_TIMER) watch_input();
        }
        KillTimer(nullptr, watch_timer);

        switch_.leave_remote_mode();
        apply_cursor_mode();  // the posted message would never be read now
        UnhookWindowsHookEx(mouse);
        UnhookWindowsHookEx(keyboard);
    }

    // Windows does not call the hooks while an app running as administrator is
    // in front, so look for input that they missed. Only input that should have
    // gone to the other device counts: working in such an app is fine.
    void watch_input() {
        LASTINPUTINFO last_input{sizeof(LASTINPUTINFO), 0};
        GetLastInputInfo(&last_input);
        core::InputWatch::Sample sample;
        sample.last_input = last_input.dwTime;
        sample.captured = calls_.load(std::memory_order_relaxed);
        sample.wants_other_device = switch_.remote() || cursor_could_cross();
        // Opening the app's process takes long for a thread that hooks wait for,
        // so it is only done when input went missing.
        const bool blocked = input_watch_.update(sample, &platform::elevated_app_in_front);
        // The input goes to the app on this PC anyway, so show the cursor here.
        if (blocked) switch_.leave_remote_mode();
        input_blocked_.store(blocked);
    }

    // For a new connection: the user may not even want to cross now.
    void forget_blocked_input() {
        input_watch_ = {};
        input_blocked_.store(false);
    }

    bool cursor_could_cross() {
        const PhysicalPixels physical;
        POINT cursor{};
        return GetCursorPos(&cursor) && switch_.could_cross_at(to_point(cursor));
    }

    static LRESULT CALLBACK keyboard_proc(int code, WPARAM wparam, LPARAM lparam) {
        Impl* self = active.load();
        if (code == HC_ACTION && self != nullptr &&
            self->timed([&] { return self->handle_key(*reinterpret_cast<KBDLLHOOKSTRUCT*>(lparam)); }) ==
                Verdict::suppress) {
            return 1;
        }
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }

    static LRESULT CALLBACK mouse_proc(int code, WPARAM wparam, LPARAM lparam) {
        Impl* self = active.load();
        if (code == HC_ACTION && self != nullptr &&
            self->timed([&] {
                return self->handle_mouse(wparam, *reinterpret_cast<MSLLHOOKSTRUCT*>(lparam));
            }) == Verdict::suppress) {
            return 1;
        }
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }

    template <class Handle>
    Verdict timed(Handle handle) {
        const std::uint64_t start = now_ticks();
        const Verdict verdict = handle();
        const std::uint64_t elapsed = now_ticks() - start;
        calls_.fetch_add(1, std::memory_order_relaxed);
        std::uint64_t slowest = slowest_ticks_.load(std::memory_order_relaxed);
        while (elapsed > slowest &&
               !slowest_ticks_.compare_exchange_weak(slowest, elapsed, std::memory_order_relaxed)) {
        }
        return verdict;
    }

    // Input another program injected is never captured or forwarded. In remote
    // mode it is still kept from local apps, which must not receive input then.
    // Scroll Lock is the exception: it always reaches Windows, which changes its
    // light, so the lock has to follow.

    Verdict handle_key(const KBDLLHOOKSTRUCT& key) {
        if (key.dwExtraInfo == light_only) return Verdict::pass;  // see set_locked()
        const bool ignored = (key.flags & LLKHF_INJECTED) != 0 && !options_.accept_injected;
        const auto usage = key_usage(key);
        if (usage && (!ignored || usage == core::hid::scroll_lock)) {
            return switch_.on_key(*usage, (key.flags & LLKHF_UP) == 0);
        }
        return switch_.on_other();  // not a key EdgeCross knows, such as a media key
    }

    Verdict handle_mouse(WPARAM message, const MSLLHOOKSTRUCT& mouse) {
        if ((mouse.flags & LLMHF_INJECTED) != 0 && !options_.accept_injected) return switch_.on_other();
        const auto wheel = static_cast<short>(HIWORD(mouse.mouseData));
        switch (message) {
            case WM_MOUSEMOVE: {
                // The would-be position already includes Windows' acceleration,
                // and may lie past the edge of the screen.
                // Measure from where the cursor really is (moves are suppressed,
                // so it only moves when the hold point is set or another program
                // moves it), not from where it should be.
                POINT current{};
                {
                    const PhysicalPixels physical;
                    GetCursorPos(&current);
                }
                if (warp_filter_.is_stale(to_point(current), to_point(mouse.pt))) return Verdict::suppress;
                return switch_.on_motion(to_point(current), to_point(mouse.pt));
            }
            case WM_LBUTTONDOWN: return switch_.on_button(core::MouseButton::left, true);
            case WM_LBUTTONUP: return switch_.on_button(core::MouseButton::left, false);
            case WM_RBUTTONDOWN: return switch_.on_button(core::MouseButton::right, true);
            case WM_RBUTTONUP: return switch_.on_button(core::MouseButton::right, false);
            case WM_MBUTTONDOWN: return switch_.on_button(core::MouseButton::middle, true);
            case WM_MBUTTONUP: return switch_.on_button(core::MouseButton::middle, false);
            case WM_XBUTTONDOWN:
            case WM_XBUTTONUP:
                return switch_.on_button(
                    HIWORD(mouse.mouseData) == XBUTTON1 ? core::MouseButton::back : core::MouseButton::forward,
                    message == WM_XBUTTONDOWN);
            case WM_MOUSEWHEEL: return switch_.on_wheel(0, -wheel);  // Windows: positive = away from the user
            case WM_MOUSEHWHEEL: return switch_.on_wheel(wheel, 0);
            default: return switch_.on_other();
        }
    }

    // Hides and holds the cursor, or restores it, to match the current mode.
    // Runs from the message loop: reloading the cursor scheme reads files, far
    // too slow for a hook callback.
    void apply_cursor_mode() {
        const bool remote = switch_.remote();
        if (remote == cursor_held_) return;
        const PhysicalPixels physical;
        if (remote) {
            warp_cursor(primary_monitor_centre());  // room to move in every direction
            hide_system_cursors();
        } else {
            warp_cursor(return_point_);  // first, because the next step is slow
            restore_system_cursors();
        }
        cursor_held_ = remote;
        remote_.store(remote);
    }

    void warp_cursor(POINT to) {
        POINT old_position{};
        GetCursorPos(&old_position);
        if (SetCursorPos(to.x, to.y)) warp_filter_.warped(to_point(old_position));
    }

    // ---- core::CaptureListener (hook thread) ----

    void on_enter_remote_mode(std::optional<core::Point> at) override {
        if (!cursor_held_) {  // otherwise the cursor is not back from the last time yet
            const PhysicalPixels physical;
            GetCursorPos(&return_point_);
        }
        PostThreadMessageW(thread_id_, apply_cursor_message, 0, 0);
        listener_.on_enter_remote_mode(at);
    }

    void on_leave_remote_mode(std::optional<core::Point> at) override {
        if (at) return_point_ = {std::lround(at->x), std::lround(at->y)};
        PostThreadMessageW(thread_id_, apply_cursor_message, 0, 0);
        listener_.on_leave_remote_mode(at);
    }

    void on_lock_changed(bool locked) override { listener_.on_lock_changed(locked); }
    void forward(const core::InputEvent& event) override { listener_.forward(event); }

    // The capture the hook procedures report to (they have no user data).
    static inline std::atomic<Impl*> active{nullptr};

    core::CaptureListener& listener_;
    const CaptureOptions options_;
    core::RemoteModeSwitch switch_;
    std::thread thread_;
    DWORD thread_id_ = 0;
    bool cursor_held_ = false;  // hook thread only
    POINT return_point_{};      // where the cursor goes when remote mode ends; hook thread only
    core::InputWatch input_watch_;            // hook thread only
    std::atomic<bool> input_blocked_{false};  // written by the hook thread, read by any
    WarpFilter warp_filter_;    // hook thread only
    std::mutex tasks_mutex_;
    std::vector<std::function<void()>> tasks_;
    // Set once the cursor matches the mode, for other threads (switch_ is hook-thread only).
    std::atomic<bool> remote_{false};
    std::atomic<std::uint64_t> calls_{0};
    std::atomic<std::uint64_t> slowest_ticks_{0};
};

WindowsCapture::WindowsCapture(core::CaptureListener& listener, CaptureOptions options)
    : impl_(std::make_unique<Impl>(listener, options)) {
    Impl* expected = nullptr;
    if (!Impl::active.compare_exchange_strong(expected, impl_.get())) {
        throw std::logic_error("only one WindowsCapture can exist at a time");
    }
    // If an earlier run crashed while the cursor was hidden, bring it back.
    restore_system_cursors();

    std::promise<DWORD> ready;
    std::future<DWORD> result = ready.get_future();
    try {
        impl_->thread_ = std::thread(
            [impl = impl_.get(), ready = std::move(ready)]() mutable { impl->run(std::move(ready)); });
    } catch (...) {
        Impl::active.store(nullptr);
        throw;
    }
    if (const DWORD error = result.get(); error != 0) {
        impl_->thread_.join();
        Impl::active.store(nullptr);
        throw std::system_error(static_cast<int>(error), std::system_category(),
                                "cannot install the keyboard and mouse hooks");
    }
}

WindowsCapture::~WindowsCapture() {
    PostThreadMessageW(impl_->thread_id_, WM_QUIT, 0, 0);
    impl_->thread_.join();  // the thread leaves remote mode before it ends
    Impl::active.store(nullptr);
}

void WindowsCapture::enter_remote_mode() {
    impl_->post([impl = impl_.get()] { impl->switch_.enter_remote_mode(); });
}

void WindowsCapture::leave_remote_mode() {
    impl_->post([impl = impl_.get()] { impl->switch_.leave_remote_mode(); });
}

void WindowsCapture::allow_remote_mode(std::shared_ptr<const core::Layout> layout) {
    impl_->post([impl = impl_.get(), layout = std::move(layout)] {
        impl->forget_blocked_input();
        impl->switch_.allow(layout);
    });
}

void WindowsCapture::disallow_remote_mode() {
    impl_->post([impl = impl_.get()] { impl->switch_.disallow(); });
}

void WindowsCapture::set_options(const core::SwitchOptions& options) {
    impl_->post([impl = impl_.get(), options] { impl->switch_.set_options(options); });
}

void WindowsCapture::set_locked(bool locked) {
    impl_->post([impl = impl_.get(), locked] {
        if (impl->switch_.locked() == locked) return;
        impl->switch_.set_locked(locked);
        // Its light shows the lock only while Scroll Lock is the lock key.
        // Windows may refuse this while an elevated app is in front.
        if (impl->switch_.options().lock_key == core::hid::scroll_lock) switch_scroll_lock_light();
    });
}

bool WindowsCapture::remote() const noexcept { return impl_->remote_.load(); }

bool WindowsCapture::input_blocked() const noexcept { return impl_->input_blocked_.load(); }

core::CaptureStats WindowsCapture::stats() const { return impl_->switch_.stats(); }

HookTiming WindowsCapture::timing() const {
    return {impl_->calls_.load(), impl_->slowest_ticks_.load() * 1'000'000 / ticks_per_second()};
}

}  // namespace edgecross::platform
