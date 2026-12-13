#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::core {

// Splits a byte stream into newline-terminated lines.
//
// Bytes arrive in arbitrary chunks (one read() call may hold half a line or
// several lines). push() returns every line the new bytes completed, without
// the trailing "\n" or "\r\n".
class LineBuffer {
public:
    explicit LineBuffer(std::size_t max_line_bytes);

    std::vector<std::string> push(std::string_view bytes);

    // True once an unfinished line grew past max_line_bytes. From then on the
    // buffer ignores further input: the connection should be closed.
    [[nodiscard]] bool overflowed() const noexcept { return overflowed_; }

private:
    std::size_t max_line_bytes_;
    std::string pending_;
    bool overflowed_ = false;
};

}  // namespace edgecross::core
