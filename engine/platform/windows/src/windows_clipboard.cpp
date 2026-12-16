#include "edgecross/platform/windows_clipboard.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "clipboard_formats.hpp"

namespace edgecross::platform {

namespace {

using namespace std::chrono_literals;

constexpr wchar_t window_class[] = L"EdgeCrossClipboard";
constexpr UINT run_tasks_message = WM_APP + 1;  // see Impl::post()
constexpr UINT end_message = WM_APP + 2;

// How long to keep trying while another program has the clipboard open.
constexpr auto open_patience = 400ms;
// How long read() and write() wait for the clipboard thread.
constexpr auto call_patience = 1000ms;
// A DIB has 3 or 4 bytes per pixel; its PNG is rarely 16 times smaller.
constexpr std::size_t max_dib_bytes = 16 * core::max_clipboard_bytes;

std::system_error last_error(const char* what) {
    return {static_cast<int>(GetLastError()), std::system_category(), what};
}

bool open_clipboard(HWND owner) {
    const auto give_up = std::chrono::steady_clock::now() + open_patience;
    while (!OpenClipboard(owner)) {
        if (std::chrono::steady_clock::now() >= give_up) return false;
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

struct ClipboardCloser {
    ClipboardCloser() = default;
    ClipboardCloser(const ClipboardCloser&) = delete;
    ClipboardCloser& operator=(const ClipboardCloser&) = delete;
    ~ClipboardCloser() { CloseClipboard(); }
};

// The bytes behind a clipboard handle: empty if there are none, nothing if
// there are more than `limit`.
std::optional<std::string> copy_global(HANDLE handle, std::size_t limit) {
    if (handle == nullptr) return std::string();
    const SIZE_T size = GlobalSize(handle);
    if (size > limit) return std::nullopt;
    const void* bytes = GlobalLock(handle);
    if (bytes == nullptr) return std::string();
    std::string data(static_cast<const char*>(bytes), size);
    GlobalUnlock(handle);
    return data;
}

// What the clipboard held, copied out so that it is closed again before the
// slow conversions.
struct RawClipboard {
    bool sensitive = false;
    bool too_big = false;
    std::wstring text;
    std::string png;
    std::string dib;
};

// One format for SetClipboardData; the memory is freed unless the clipboard took it.
class GlobalData {
public:
    GlobalData(UINT format, const void* bytes, std::size_t size)
        : format_(format), memory_(GlobalAlloc(GMEM_MOVEABLE, size)) {
        if (memory_ == nullptr) return;
        if (void* target = GlobalLock(memory_)) {
            std::memcpy(target, bytes, size);
            GlobalUnlock(memory_);
        } else {
            GlobalFree(memory_);
            memory_ = nullptr;
        }
    }
    ~GlobalData() {
        if (memory_ != nullptr) GlobalFree(memory_);
    }
    GlobalData(GlobalData&& other) noexcept : format_(other.format_), memory_(std::exchange(other.memory_, nullptr)) {}
    GlobalData(const GlobalData&) = delete;
    GlobalData& operator=(const GlobalData&) = delete;
    GlobalData& operator=(GlobalData&&) = delete;

    // Call with the clipboard open and emptied.
    void put() {
        if (memory_ != nullptr && SetClipboardData(format_, memory_) != nullptr) memory_ = nullptr;
    }

private:
    UINT format_;
    HGLOBAL memory_;
};

}  // namespace

struct WindowsClipboard::Impl {
    // Set on the clipboard thread before the constructor returns, then only read.
    HWND window = nullptr;
    std::thread thread;
    const UINT png_format = RegisterClipboardFormatW(L"PNG");
    const UINT exclude_format = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    const UINT history_format = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    // What change_count() said before the last write(); it says so again while
    // the clipboard still holds what was written. Written on the clipboard
    // thread, read on any.
    std::atomic<std::uint64_t> count_before_write = 0;

    std::mutex tasks_mutex;
    std::vector<std::function<void()>> tasks;

    std::uint64_t change_count() const {
        if (GetClipboardOwner() == window) return count_before_write.load();
        return GetClipboardSequenceNumber();
    }

    // Runs `task` on the clipboard thread, soon and in order.
    void post(std::function<void()> task) {
        {
            const std::lock_guard lock(tasks_mutex);
            tasks.push_back(std::move(task));
        }
        PostMessageW(window, run_tasks_message, 0, 0);
    }

    // Runs `work` on the clipboard thread and returns its result, or nothing
    // if that takes too long. Then it still runs, and its result is dropped.
    template <class Work>
    std::optional<std::invoke_result_t<Work&>> call(Work work) {
        using Result = std::invoke_result_t<Work&>;
        auto promise = std::make_shared<std::promise<Result>>();
        std::future<Result> future = promise->get_future();
        post([promise, work = std::move(work)]() mutable {
            try {
                promise->set_value(work());
            } catch (...) {
                promise->set_exception(std::current_exception());
            }
        });
        if (future.wait_for(call_patience) != std::future_status::ready) return std::nullopt;
        return future.get();
    }

    // ---- clipboard thread ----

    void run(std::promise<void> ready) {
        WNDCLASSW description{};
        description.lpfnWndProc = &DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = window_class;
        if (RegisterClassW(&description) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            ready.set_exception(std::make_exception_ptr(last_error("cannot register the clipboard window")));
            return;
        }
        // The clipboard needs a window to own what EdgeCross puts there.
        window = CreateWindowExW(0, window_class, L"EdgeCross clipboard", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                 description.hInstance, nullptr);
        if (window == nullptr) {
            ready.set_exception(std::make_exception_ptr(last_error("cannot create the clipboard window")));
            return;
        }
        ready.set_value();

        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (message.message == end_message) break;
            if (message.message == run_tasks_message) {
                run_tasks();
            } else {
                DispatchMessageW(&message);
            }
        }
        DestroyWindow(window);  // what was written stays on the clipboard
    }

    void run_tasks() {
        std::vector<std::function<void()>> pending;
        {
            const std::lock_guard lock(tasks_mutex);
            pending.swap(tasks);
        }
        for (const auto& task : pending) task();
    }

    RawClipboard copy_out() const {
        RawClipboard raw;
        if (!open_clipboard(window)) return raw;  // busy: as if empty
        const ClipboardCloser closer;

        std::optional<std::string> history_permission;
        if (IsClipboardFormatAvailable(history_format)) {
            history_permission = copy_global(GetClipboardData(history_format), 4096).value_or(std::string());
        }
        raw.sensitive = is_sensitive(IsClipboardFormatAvailable(exclude_format) != FALSE, history_permission);
        if (raw.sensitive) return raw;

        if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
            const SIZE_T size = GlobalSize(handle);
            if (const auto* text = static_cast<const wchar_t*>(GlobalLock(handle))) {
                const std::size_t length = wcsnlen(text, size / sizeof(wchar_t));
                // Too much even if it were all "\r\n", which becomes one byte.
                raw.too_big = length > 2 * core::max_clipboard_bytes;
                if (!raw.too_big) raw.text.assign(text, length);
                GlobalUnlock(handle);
                if (raw.too_big) return raw;
            }
        }

        if (IsClipboardFormatAvailable(png_format)) {
            std::optional<std::string> png = copy_global(GetClipboardData(png_format), core::max_clipboard_bytes);
            raw.too_big = !png;
            if (raw.too_big) return raw;
            if (is_png(*png)) {
                raw.png = std::move(*png);
                return raw;
            }
        }
        // Windows makes each of these from the other, and from CF_BITMAP. Only CF_DIBV5 can have alpha.
        for (const UINT format : {UINT{CF_DIBV5}, UINT{CF_DIB}}) {
            if (!IsClipboardFormatAvailable(format)) continue;
            std::optional<std::string> dib = copy_global(GetClipboardData(format), max_dib_bytes);
            raw.too_big = !dib;
            if (raw.too_big || !dib->empty()) {
                if (dib) raw.dib = std::move(*dib);
                break;
            }
        }
        return raw;
    }

    void put(std::vector<GlobalData>& formats, std::uint64_t count) {
        if (!open_clipboard(window)) return;
        const ClipboardCloser closer;
        count_before_write = count;
        if (!EmptyClipboard()) return;  // makes the window the owner
        for (GlobalData& format : formats) format.put();
    }
};

WindowsClipboard::WindowsClipboard() : impl_(std::make_unique<Impl>()) {
    std::promise<void> ready;
    std::future<void> result = ready.get_future();
    impl_->thread =
        std::thread([impl = impl_.get(), ready = std::move(ready)]() mutable { impl->run(std::move(ready)); });
    try {
        result.get();
    } catch (...) {
        impl_->thread.join();
        throw;
    }
}

WindowsClipboard::~WindowsClipboard() {
    PostMessageW(impl_->window, end_message, 0, 0);
    impl_->thread.join();
}

std::uint64_t WindowsClipboard::change_count() { return impl_->change_count(); }

core::ClipboardSnapshot WindowsClipboard::read() {
    try {
        std::optional<RawClipboard> raw = impl_->call([impl = impl_.get()] { return impl->copy_out(); });
        core::ClipboardSnapshot snapshot;
        if (!raw) return snapshot;  // another program held it too long: as if empty
        snapshot.sensitive = raw->sensitive;
        snapshot.too_big = raw->too_big;
        if (snapshot.sensitive || snapshot.too_big) return snapshot;

        core::ClipboardContent content;
        if (std::string text = text_from_clipboard(raw->text); !text.empty()) {
            content.items.push_back({std::string(core::text_mime_type), std::move(text)});
        }
        std::optional<std::string> png;
        if (!raw->png.empty()) {
            png = std::move(raw->png);
        } else if (!raw->dib.empty()) {
            png = png_from_dib(raw->dib);
        }
        if (png) content.items.push_back({std::string(core::png_mime_type), std::move(*png)});

        if (content.size() > core::max_clipboard_bytes) {
            snapshot.too_big = true;
        } else {
            snapshot.content = std::move(content);
        }
        return snapshot;
    } catch (...) {
        return {};  // out of memory, most likely
    }
}

void WindowsClipboard::write(const core::ClipboardContent& content) {
    try {
        // Converted here, so that the clipboard stays open only briefly.
        auto formats = std::make_shared<std::vector<GlobalData>>();
        bool has_text = false;
        bool has_image = false;
        for (const core::ClipboardItem& item : content.items) {
            if (item.mime_type == core::text_mime_type && !has_text) {
                has_text = true;
                const std::wstring text = clipboard_text(item.data);
                formats->emplace_back(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
            } else if (item.mime_type == core::png_mime_type && !has_image && is_png(item.data)) {
                has_image = true;
                formats->emplace_back(impl_->png_format, item.data.data(), item.data.size());
                if (const std::optional<std::string> dib = dibv5_from_png(item.data)) {
                    formats->emplace_back(CF_DIBV5, dib->data(), dib->size());
                }
            }
        }
        if (formats->empty()) return;
        const std::uint64_t count = impl_->change_count();
        impl_->call([impl = impl_.get(), formats, count] {
            impl->put(*formats, count);
            return true;
        });
    } catch (...) {
        // A clipboard that cannot be written is no reason to stop sharing the keyboard and mouse.
    }
}

}  // namespace edgecross::platform
