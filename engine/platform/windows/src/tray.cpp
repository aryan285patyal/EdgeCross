#include "edgecross/platform/tray.hpp"

#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstring>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include "wide_text.hpp"

namespace edgecross::platform {

namespace {

constexpr wchar_t window_class[] = L"EdgeCrossTray";
constexpr UINT icon_message = WM_APP + 1;    // something happened to the icon
constexpr UINT refresh_message = WM_APP + 2;  // show() was called
constexpr UINT end_message = WM_APP + 3;
constexpr UINT notify_message = WM_APP + 4;  // notify() was called
constexpr UINT_PTR try_again_timer = 1;
constexpr UINT try_again_milliseconds = 2000;
constexpr UINT icon_id = 1;

std::system_error last_error(const char* what) {
    return {static_cast<int>(GetLastError()), std::system_category(), what};
}

// Whether the task bar is dark. Windows has no API for this.
bool dark_task_bar() {
    DWORD light = 0;
    DWORD size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

// A single "&" would underline the next letter.
std::wstring menu_text(const std::string& text) {
    std::wstring result;
    for (const wchar_t c : to_wide(text)) result += c == L'&' ? L"&&" : std::wstring(1, c);
    return result;
}

HICON make_icon(const core::Image& image) {
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = image.size;
    header.bV5Height = -image.size;  // negative: rows from the top
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void* pixels = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &pixels,
                                     nullptr, 0);
    if (color == nullptr) return nullptr;
    std::memcpy(pixels, image.pixels.data(), image.pixels.size() * sizeof(image.pixels[0]));
    HBITMAP mask = CreateBitmap(image.size, image.size, 1, 1, nullptr);  // unused: the pixels have alpha
    ICONINFO info{TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

class WindowsTray final : public core::Tray {
public:
    WindowsTray(ActionHandler on_action, std::function<void()> on_session_end)
        : on_action_(std::move(on_action)), on_session_end_(std::move(on_session_end)) {
        std::promise<void> ready;
        std::future<void> result = ready.get_future();
        thread_ = std::thread([this, ready = std::move(ready)]() mutable { run(std::move(ready)); });
        try {
            result.get();
        } catch (...) {
            thread_.join();
            throw;
        }
    }

    ~WindowsTray() override {
        PostMessageW(window_, end_message, 0, 0);
        thread_.join();
    }

    void show(const core::TrayView& view) override {
        {
            const std::lock_guard lock(mutex_);
            view_ = view;
        }
        PostMessageW(window_, refresh_message, 0, 0);
    }

    void notify(const core::Problem& problem) override {
        post_notification({problem.title, problem.details, true, core::TrayAction::show_problem});
    }

    void inform(const core::Notice& notice) override {
        post_notification({notice.title, notice.details, false, core::TrayAction::show_layout});
    }

private:
    struct Notification {
        std::string title;
        std::string details;
        bool warning = false;
        core::TrayAction on_click = core::TrayAction::show_problem;
    };

    void post_notification(Notification notification) {
        {
            const std::lock_guard lock(mutex_);
            notification_ = std::move(notification);
        }
        PostMessageW(window_, notify_message, 0, 0);
    }

    void run(std::promise<void> ready) {
        // Windows otherwise scales the menu and the icon, which makes them blurry.
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        try {
            create_window();
        } catch (...) {
            ready.set_exception(std::current_exception());
            return;
        }
        ready.set_value();
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
        if (icon_ != nullptr) DestroyIcon(icon_);
    }

    void create_window() {
        task_bar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSW description{};
        description.lpfnWndProc = &window_proc;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = window_class;
        if (RegisterClassW(&description) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throw last_error("cannot register the tray window");
        }
        // A normal window that is never shown: message-only windows do not hear
        // about the task bar, the theme or the end of the session.
        window_ = CreateWindowExW(0, window_class, L"EdgeCross", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                                  description.hInstance, this);
        if (window_ == nullptr) throw last_error("cannot create the tray window");
    }

    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<WindowsTray*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self != nullptr && self->handle(window, message, wparam, lparam)) return 0;
        return DefWindowProcW(window, message, wparam, lparam);
    }

    // Returns whether Windows has nothing left to do.
    bool handle(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == task_bar_created_) {  // also when only its scaling changed
            refresh(window);
            return true;
        }
        switch (message) {
            case refresh_message:
            case WM_TIMER: refresh(window); return true;
            case end_message: DestroyWindow(window); return true;
            case notify_message: show_notification(window); return true;
            case WM_CLOSE:  // another program asks EdgeCross to end
                on_action_(core::TrayAction::quit);
                return true;
            case WM_SETTINGCHANGE:  // perhaps the theme
            case WM_DPICHANGED: refresh(window); return false;
            case icon_message:
                if (LOWORD(lparam) == WM_CONTEXTMENU) {
                    open_menu(window, {GET_X_LPARAM(wparam), GET_Y_LPARAM(wparam)});
                } else if (LOWORD(lparam) == NIN_SELECT || LOWORD(lparam) == NIN_KEYSELECT) {
                    on_action_(core::TrayAction::open_settings);
                } else if (LOWORD(lparam) == NIN_BALLOONUSERCLICK) {
                    on_action_(on_click_);  // what the notification shown last is about
                }
                return true;
            case WM_ENDSESSION:
                if (wparam != 0) on_session_end_();
                return true;
            case WM_DESTROY: {
                NOTIFYICONDATAW data = icon_data(window);
                Shell_NotifyIconW(NIM_DELETE, &data);
                PostQuitMessage(0);
                return true;
            }
            default: return false;
        }
    }

    core::TrayView view() {
        const std::lock_guard lock(mutex_);
        return view_;
    }

    static NOTIFYICONDATAW icon_data(HWND window) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window;
        data.uID = icon_id;
        return data;
    }

    void refresh(HWND window) {
        const core::TrayView view = this->view();
        const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(window));
        HICON icon = make_icon(core::draw_tray_icon(view.icon, size, dark_task_bar()));

        NOTIFYICONDATAW data = icon_data(window);
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        data.uCallbackMessage = icon_message;
        data.hIcon = icon;
        const std::wstring tip = to_wide("EdgeCross: " + view.status);
        tip.copy(data.szTip, std::size(data.szTip) - 1);  // Windows shows no more than this
        // Ask every time instead of remembering: the task bar forgets the icon
        // when it restarts, and while it is busy it may add one and still fail.
        if (Shell_NotifyIconW(NIM_MODIFY, &data) || Shell_NotifyIconW(NIM_ADD, &data)) {
            KillTimer(window, try_again_timer);
            data.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &data);
        } else {  // no task bar yet, or it is too busy
            SetTimer(window, try_again_timer, try_again_milliseconds, nullptr);
        }
        if (icon_ != nullptr) DestroyIcon(icon_);
        icon_ = icon;
    }

    // Windows 10 and 11 show this as a notification of their own, which
    // replaces the one before.
    void show_notification(HWND window) {
        std::optional<Notification> notification;
        {
            const std::lock_guard lock(mutex_);
            notification = std::exchange(notification_, std::nullopt);
        }
        if (!notification) return;
        on_click_ = notification->on_click;
        NOTIFYICONDATAW data = icon_data(window);
        data.uFlags = NIF_INFO;
        data.dwInfoFlags = (notification->warning ? NIIF_WARNING : NIIF_INFO) | NIIF_RESPECT_QUIET_TIME;
        to_wide(notification->title).copy(data.szInfoTitle, std::size(data.szInfoTitle) - 1);
        to_wide(notification->details).copy(data.szInfo, std::size(data.szInfo) - 1);
        Shell_NotifyIconW(NIM_MODIFY, &data);  // no icon yet: the tray menu still says it
    }

    void open_menu(HWND window, POINT at) {
        const core::TrayView view = this->view();
        HMENU menu = CreatePopupMenu();
        for (std::size_t i = 0; i < view.items.size(); ++i) {
            const core::TrayItem& item = view.items[i];
            UINT flags = item.text.empty() ? MF_SEPARATOR : MF_STRING;
            if (!item.enabled) flags |= MF_GRAYED;
            if (item.checked.value_or(false)) flags |= MF_CHECKED;
            AppendMenuW(menu, flags, i + 1, menu_text(item.text).c_str());
        }
        SetForegroundWindow(window);  // otherwise a click elsewhere does not close the menu
        const UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) != 0 ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
        const int chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | side, at.x, at.y, window, nullptr);
        DestroyMenu(menu);
        if (chosen > 0) {
            if (const auto action = view.items[static_cast<std::size_t>(chosen - 1)].action) on_action_(*action);
        }
    }

    const ActionHandler on_action_;
    const std::function<void()> on_session_end_;
    std::mutex mutex_;
    core::TrayView view_;
    std::optional<Notification> notification_;  // not shown yet
    core::TrayAction on_click_ = core::TrayAction::show_problem;  // only on the window's thread
    std::thread thread_;
    HWND window_ = nullptr;  // set before the constructor returns
    // Only used on the tray's thread:
    UINT task_bar_created_ = 0;
    HICON icon_ = nullptr;
};

}  // namespace

std::unique_ptr<core::Tray> make_tray(core::Tray::ActionHandler on_action, std::function<void()> on_session_end) {
    return std::make_unique<WindowsTray>(std::move(on_action), std::move(on_session_end));
}

}  // namespace edgecross::platform
