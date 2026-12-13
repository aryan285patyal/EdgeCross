#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::core {

// A QUIC stream is a stream of bytes, so each message on it is sent as a
// frame: its length as 4 bytes (big-endian), then the message.
[[nodiscard]] std::string encode_frame(std::string_view message);

// Cuts received bytes back into messages.
class FrameDecoder {
public:
    explicit FrameDecoder(std::size_t max_message_size) : max_message_size_(max_message_size) {}

    // Adds received bytes and returns the messages they complete.
    std::vector<std::string> push(std::string_view bytes);

    // The other side announced a message over the limit. No more messages come
    // out; the connection must be closed.
    [[nodiscard]] bool overflowed() const noexcept { return overflowed_; }

private:
    std::size_t max_message_size_;
    std::string buffer_;
    bool overflowed_ = false;
};

}  // namespace edgecross::core
