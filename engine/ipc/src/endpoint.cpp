#include "edgecross/ipc/endpoint.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <lmcons.h>
#else
#include <unistd.h>
#include <cstdlib>
#endif

namespace edgecross::ipc {

std::string sanitize_user_name(std::u16string_view user_name) {
    std::string out;
    out.reserve(user_name.size());
    for (char16_t c : user_name) {
        const bool keep = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
                          (c >= u'0' && c <= u'9') || c == u'.' || c == u'_' || c == u'-';
        out.push_back(keep ? static_cast<char>(c) : '_');
    }
    return out;
}

std::string windows_endpoint(std::u16string_view user_name) {
    return R"(\\.\pipe\edgecross-engine-)" + sanitize_user_name(user_name);
}

std::string linux_endpoint(std::string_view xdg_runtime_dir, unsigned long uid) {
    if (!xdg_runtime_dir.empty()) {
        return std::string(xdg_runtime_dir) + "/edgecross/engine.sock";
    }
    return "/tmp/edgecross-" + std::to_string(uid) + "/engine.sock";
}

std::string default_endpoint() {
#ifdef _WIN32
    wchar_t name[UNLEN + 1];
    DWORD size = UNLEN + 1;
    if (!GetUserNameW(name, &size)) return windows_endpoint(u"unknown");
    // size includes the terminating null.
    return windows_endpoint(std::u16string_view(reinterpret_cast<const char16_t*>(name), size - 1));
#else
    const char* runtime_dir = std::getenv("XDG_RUNTIME_DIR");
    return linux_endpoint(runtime_dir ? runtime_dir : "", static_cast<unsigned long>(getuid()));
#endif
}

}  // namespace edgecross::ipc
