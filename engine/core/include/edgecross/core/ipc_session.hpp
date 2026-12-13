#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/core/line_buffer.hpp"

namespace edgecross::core {

// One connected UI client, independent of the transport (named pipe, Unix
// socket). Feed it the bytes read from the connection and write back whatever
// it returns. Requests and responses are newline-delimited JSON-RPC 2.0.
class IpcSession {
public:
    static constexpr std::size_t default_max_request_bytes = 1024 * 1024;

    explicit IpcSession(const JsonRpcDispatcher& dispatcher,
                        std::size_t max_request_bytes = default_max_request_bytes);

    // Returns the bytes to send back (possibly empty).
    [[nodiscard]] std::string on_bytes(std::string_view bytes);

    // True when the transport should close the connection (after sending
    // whatever on_bytes() returned).
    [[nodiscard]] bool should_close() const noexcept { return should_close_; }

private:
    const JsonRpcDispatcher& dispatcher_;
    LineBuffer lines_;
    bool should_close_ = false;
};

}  // namespace edgecross::core
