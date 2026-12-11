#include "edgecross/core/line_buffer.hpp"

namespace edgecross::core {

LineBuffer::LineBuffer(std::size_t max_line_bytes) : max_line_bytes_(max_line_bytes) {}

std::vector<std::string> LineBuffer::push(std::string_view bytes) {
    std::vector<std::string> lines;
    if (overflowed_) return lines;

    std::size_t start = 0;
    while (start < bytes.size()) {
        const auto newline = bytes.find('\n', start);
        const auto end = newline == std::string_view::npos ? bytes.size() : newline;
        pending_.append(bytes.substr(start, end - start));

        // The limit applies to the line's content, so a trailing "\r" is allowed past it.
        const bool ends_with_cr = !pending_.empty() && pending_.back() == '\r';
        const std::size_t content_size = pending_.size() - ((ends_with_cr && newline != std::string_view::npos) ? 1 : 0);
        if (content_size > max_line_bytes_) {
            overflowed_ = true;
            pending_.clear();
            return {};
        }

        if (newline == std::string_view::npos) break;

        if (ends_with_cr) pending_.pop_back();
        lines.push_back(std::move(pending_));
        pending_.clear();
        start = newline + 1;
    }
    return lines;
}

}  // namespace edgecross::core
