#include "edgecross/platform/launch.hpp"

#include <windows.h>

#include <string>
#include <system_error>

namespace edgecross::platform {

void launch(const std::filesystem::path& program, const std::vector<std::filesystem::path>& arguments) {
    // Windows passes one string. No argument EdgeCross uses contains a quote
    // or ends in a backslash, which would need more than this.
    std::wstring command = L"\"" + program.wstring() + L"\"";
    for (const std::filesystem::path& argument : arguments) command += L" \"" + argument.wstring() + L"\"";

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr,
                        &startup, &process)) {
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                "cannot start the program");
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

}  // namespace edgecross::platform
