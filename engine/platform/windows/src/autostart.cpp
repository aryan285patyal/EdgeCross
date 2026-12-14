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

void remove(const std::wstring& key, const char* what) {
    const LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, key.c_str(), value_name);
    if (status != ERROR_FILE_NOT_FOUND) check(status, what);
}

}  // namespace

Autostart::Autostart(std::wstring run_key, std::wstring approved_key)
    : run_key_(std::move(run_key)), approved_key_(std::move(approved_key)) {}

void Autostart::enable(const std::filesystem::path& program) const {
    const std::wstring command = L"\"" + program.wstring() + L"\"";
    check(RegSetKeyValueW(HKEY_CURRENT_USER, run_key_.c_str(), value_name, REG_SZ, command.c_str(),
                          static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))),
          "cannot turn autostart on");
    remove(approved_key_, "cannot turn autostart on");  // without it, the program starts
}

void Autostart::disable() const { remove(run_key_, "cannot turn autostart off"); }

bool Autostart::enabled() const {
    const LSTATUS status =
        RegGetValueW(HKEY_CURRENT_USER, run_key_.c_str(), value_name, RRF_RT_REG_SZ, nullptr, nullptr, nullptr);
    if (status == ERROR_FILE_NOT_FOUND) return false;
    check(status, "cannot read the autostart setting");

    // Task Manager's switch: the first byte is odd when it is off. Undocumented.
    BYTE approved[32]{};
    DWORD size = sizeof(approved);
    RegGetValueW(HKEY_CURRENT_USER, approved_key_.c_str(), value_name, RRF_RT_REG_BINARY, nullptr, approved, &size);
    return (approved[0] & 1) == 0;
}

}  // namespace edgecross::platform
