#include "edgecross/core/frame.hpp"

#include <cstdint>

namespace edgecross::core {

namespace {

constexpr std::size_t header_size = 4;

std::size_t read_length(std::string_view header) {
    std::size_t length = 0;
    for (std::size_t i = 0; i < header_size; ++i) {
        length = length << 8 | static_cast<std::uint8_t>(header[i]);
    }
    return length;
}

}  // namespace

std::string encode_frame(std::string_view message) {
    const auto length = static_cast<std::uint32_t>(message.size());
    std::string frame;
    frame.reserve(header_size + message.size());
    for (int shift = 24; shift >= 0; shift -= 8) frame += static_cast<char>(length >> shift & 0xFF);
    frame += message;
    return frame;
}

std::vector<std::string> FrameDecoder::push(std::string_view bytes) {
    std::vector<std::string> messages;
    if (overflowed_) return messages;
    buffer_ += bytes;

    std::size_t start = 0;
    while (buffer_.size() - start >= header_size) {
        const std::size_t length = read_length(std::string_view(buffer_).substr(start, header_size));
        if (length > max_message_size_) {
            overflowed_ = true;
            buffer_.clear();
            return messages;
        }
        if (buffer_.size() - start - header_size < length) break;
        messages.push_back(buffer_.substr(start + header_size, length));
        start += header_size + length;
    }
    buffer_.erase(0, start);
    return messages;
}

}  // namespace edgecross::core
