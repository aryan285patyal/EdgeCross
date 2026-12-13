#include "edgecross/platform/windows_capture.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <iterator>
#include <future>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>

#include "edgecross/core/scancode.hpp"

namespace edgecross::platform {

namespace {

using core::Verdict;

// Thread messages for the hook thread.
constexpr UINT enter_remote_message = WM_APP + 1;
constexpr UINT leave_remote_message = WM_APP + 2;
constexpr UINT apply_cursor_message = WM_APP + 3;  // hide/hold or restore the cursor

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

// Low-level hooks report physical pixels, but the engine is not DPI-aware, so
// on a scaled display its cursor functions use scaled coordinates. Cursor code
// switches its thread to per-monitor awareness for its duration so both agree.
class PhysicalPixels {
public:
    PhysicalPixels() : previous_(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {}
    ~PhysicalPixels() {
        if (previous_ != nullptr) SetThreadDpiAwarenessContext(previous_);
    }
    PhysicalPixels(const PhysicalPixels&) = delete;
    PhysicalPixels& operator=(const PhysicalPixels&) = delete;

private:
    DPI_AWARENESS_CONTEXT previous_;
};

POINT primary_monitor_centre() {
    return {GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2};
}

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
        : listener_(listener), options_(options), switch_(options.hotkey, *this) {}

    // ---- hook thread ----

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
        ready.set_value(0);

        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == enter_remote_message) switch_.enter_remote_mode();
            if (msg.message == leave_remote_message) switch_.leave_remote_mode();
            if (msg.message == apply_cursor_message) apply_cursor_mode();
        }

        switch_.leave_remote_mode();
        apply_cursor_mode();  // the posted message would never be read now
        UnhookWindowsHookEx(mouse);
        UnhookWindowsHookEx(keyboard);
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

    Verdict handle_key(const KBDLLHOOKSTRUCT& key) {
        if ((key.flags & LLKHF_INJECTED) != 0 && !options_.accept_injected) return switch_.on_other();
        const bool pressed = (key.flags & LLKHF_UP) == 0;
        if (const auto usage = key_usage(key)) return switch_.on_key(*usage, pressed);
        return switch_.on_other();  // not a key EdgeCross knows, such as a media key
    }

    Verdict handle_mouse(WPARAM message, const MSLLHOOKSTRUCT& mouse) {
        if ((mouse.flags & LLMHF_INJECTED) != 0 && !options_.accept_injected) return switch_.on_other();
        const auto wheel = static_cast<short>(HIWORD(mouse.mouseData));
        switch (message) {
            case WM_MOUSEMOVE: {
                if (!switch_.remote()) return switch_.on_motion(0, 0);
                // The would-be position already includes Windows' acceleration.
                // Measure from where the cursor really is (moves are suppressed,
                // so it only moves when the hold point is set or another program
                // moves it), not from where it should be.
                POINT current{};
                {
                    const PhysicalPixels physical;
                    GetCursorPos(&current);
                }
                const int dx = mouse.pt.x - current.x;
                const int dy = mouse.pt.y - current.y;
                if (dx == 0 && dy == 0) return Verdict::suppress;
                return switch_.on_motion(dx, dy);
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
            GetCursorPos(&return_point_);
            const POINT hold = primary_monitor_centre();  // room to move in every direction
            SetCursorPos(hold.x, hold.y);
            hide_system_cursors();
        } else {
            restore_system_cursors();
            SetCursorPos(return_point_.x, return_point_.y);
        }
        cursor_held_ = remote;
        remote_.store(remote);
    }

    // ---- core::CaptureListener (hook thread) ----

    void on_remote_mode_changed(bool remote) override {
        PostThreadMessageW(thread_id_, apply_cursor_message, 0, 0);
        listener_.on_remote_mode_changed(remote);
    }

    void forward(const core::InputEvent& event) override { listener_.forward(event); }

    // The capture the hook procedures report to (they have no user data).
    static inline std::atomic<Impl*> active{nullptr};

    core::CaptureListener& listener_;
    const CaptureOptions options_;
    core::RemoteModeSwitch switch_;
    std::thread thread_;
    DWORD thread_id_ = 0;
    bool cursor_held_ = false;  // hook thread only
    POINT return_point_{};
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

void WindowsCapture::enter_remote_mode() { PostThreadMessageW(impl_->thread_id_, enter_remote_message, 0, 0); }

void WindowsCapture::leave_remote_mode() { PostThreadMessageW(impl_->thread_id_, leave_remote_message, 0, 0); }

void WindowsCapture::allow_remote_mode(bool allowed) {
    impl_->switch_.allow(allowed);
    if (!allowed) leave_remote_mode();
}

bool WindowsCapture::remote() const noexcept { return impl_->remote_.load(); }

core::CaptureStats WindowsCapture::stats() const { return impl_->switch_.stats(); }

HookTiming WindowsCapture::timing() const {
    return {impl_->calls_.load(), impl_->slowest_ticks_.load() * 1'000'000 / ticks_per_second()};
}

}  // namespace edgecross::platform
