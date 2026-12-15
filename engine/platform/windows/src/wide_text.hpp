#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace edgecross::platform {

// UTF-8 to the UTF-16 that Windows uses.
inline std::wstring to_wide(std::string_view text) {
    const int length = static_cast<int>(text.size());
    const int wide_length = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(wide_length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), wide_length);
    return wide;
}

}  // namespace edgecross::platform
