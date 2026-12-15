#include "edgecross/platform/paths.hpp"

#include <windows.h>

#include <stdexcept>
#include <string>

namespace edgecross::platform {

namespace {

constexpr DWORD longest_path = 32768;  // that Windows allows

}  // namespace

std::filesystem::path executable_path() {
    std::wstring path(longest_path, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), longest_path));
    return path;
}

std::filesystem::path settings_folder() {
    std::wstring app_data(longest_path, L'\0');
    app_data.resize(GetEnvironmentVariableW(L"APPDATA", app_data.data(), longest_path));
    if (app_data.empty()) throw std::runtime_error("APPDATA is not set");
    return std::filesystem::path(app_data) / "EdgeCross";
}

std::string device_name() {
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD length = MAX_COMPUTERNAME_LENGTH + 1;
    if (!GetComputerNameW(name, &length)) return "Windows PC";
    const int size = WideCharToMultiByte(CP_UTF8, 0, name, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
    std::string text(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, name, static_cast<int>(length), text.data(), size, nullptr, nullptr);
    return text;
}

}  // namespace edgecross::platform
