#include "edgecross/platform/elevation.hpp"

#include <windows.h>

namespace edgecross::platform {

namespace {

// The integrity level of a process: medium for normal apps, high for those
// running as administrator. Returns false if it cannot be read.
bool integrity_level(HANDLE process, DWORD& level) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
    DWORD size = 0;
    GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    bool found = false;
    if (size >= sizeof(TOKEN_MANDATORY_LABEL)) {
        auto* label = static_cast<TOKEN_MANDATORY_LABEL*>(HeapAlloc(GetProcessHeap(), 0, size));
        if (label != nullptr) {
            if (GetTokenInformation(token, TokenIntegrityLevel, label, size, &size)) {
                const DWORD count = *GetSidSubAuthorityCount(label->Label.Sid);
                level = *GetSidSubAuthority(label->Label.Sid, count - 1);
                found = true;
            }
            HeapFree(GetProcessHeap(), 0, label);
        }
    }
    CloseHandle(token);
    return found;
}

}  // namespace

bool elevated_app_in_front() {
    HWND window = GetForegroundWindow();
    if (window == nullptr) return false;
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    if (process_id == 0 || process_id == GetCurrentProcessId()) return false;

    DWORD ours = 0;
    if (!integrity_level(GetCurrentProcess(), ours)) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr) return false;  // such as a protected system process; nothing to say then
    DWORD theirs = 0;
    // A normal app may not read the token of one running as administrator:
    // that alone says it has more rights.
    const bool readable = integrity_level(process, theirs);
    const bool denied = !readable && GetLastError() == ERROR_ACCESS_DENIED;
    CloseHandle(process);
    return denied || (readable && theirs > ours);
}

}  // namespace edgecross::platform
