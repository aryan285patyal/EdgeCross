#include "edgecross/platform/autostart.hpp"

#include <windows.h>

#include <system_error>
#include <utility>

namespace edgecross::platform {

namespace {

constexpr wchar_t value_name[] = L"EdgeCross";

void check(LSTATUS status, const char* what) {
    if (status != ERROR_SUCCESS) throw std::system_error(static_cast<int>(status), std::system_category(), what);
}

}  // namespace

Autostart::Autostart(std::wstring key) : key_(std::move(key)) {}

void Autostart::enable(const std::filesystem::path& program) const {
    const std::wstring command = L"\"" + program.wstring() + L"\"";
    check(RegSetKeyValueW(HKEY_CURRENT_USER, key_.c_str(), value_name, REG_SZ, command.c_str(),
                          static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))),
          "cannot turn autostart on");
}

void Autostart::disable() const {
    const LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, key_.c_str(), value_name);
    if (status != ERROR_FILE_NOT_FOUND) check(status, "cannot turn autostart off");
}

bool Autostart::enabled() const {
    const LSTATUS status =
        RegGetValueW(HKEY_CURRENT_USER, key_.c_str(), value_name, RRF_RT_REG_SZ, nullptr, nullptr, nullptr);
    if (status != ERROR_FILE_NOT_FOUND) check(status, "cannot read the autostart setting");
    return status == ERROR_SUCCESS;
}

}  // namespace edgecross::platform
