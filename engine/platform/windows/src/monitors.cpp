#include "edgecross/platform/monitors.hpp"

#include <windows.h>

#include <shellscalingapi.h>

#include <string>
#include <string_view>

#include "physical_pixels.hpp"

namespace edgecross::platform {

namespace {

// The size the monitor reports, or 0 x 0 if it reports none.
core::Size reported_size(const wchar_t* device) {
    const HDC dc = CreateDCW(device, nullptr, nullptr, nullptr);
    if (dc == nullptr) return {};
    const core::Size size{static_cast<double>(GetDeviceCaps(dc, HORZSIZE)),
                          static_cast<double>(GetDeviceCaps(dc, VERTSIZE))};
    DeleteDC(dc);
    return size;
}

// "\\.\DISPLAY1" without the prefix. Device names are plain ASCII.
std::string short_name(std::wstring_view device) {
    if (device.starts_with(L"\\\\.\\")) device.remove_prefix(4);
    std::string name;
    for (const wchar_t c : device) name += static_cast<char>(c);
    return name;
}

BOOL CALLBACK add_monitor(HMONITOR handle, HDC, LPRECT, LPARAM data) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(handle, &info)) return TRUE;
    UINT dpi_x = USER_DEFAULT_SCREEN_DPI;
    UINT dpi_y = USER_DEFAULT_SCREEN_DPI;
    GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y);

    const RECT& area = info.rcMonitor;
    const core::Size pixels{static_cast<double>(area.right - area.left),
                            static_cast<double>(area.bottom - area.top)};
    reinterpret_cast<std::vector<core::Monitor>*>(data)->push_back(
        {short_name(info.szDevice),
         {static_cast<double>(area.left), static_cast<double>(area.top)},
         pixels,
         core::physical_size(pixels, reported_size(info.szDevice), dpi_x)});
    return TRUE;
}

}  // namespace

std::vector<core::Monitor> read_monitors() {
    const PhysicalPixels physical;
    std::vector<core::Monitor> monitors;
    EnumDisplayMonitors(nullptr, nullptr, add_monitor, reinterpret_cast<LPARAM>(&monitors));
    return monitors;
}

}  // namespace edgecross::platform
