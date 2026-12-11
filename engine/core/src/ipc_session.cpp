#include "edgecross/core/ipc_session.hpp"

#include <algorithm>

namespace edgecross::core {

namespace {

bool is_blank(const std::string& line) {
    return std::all_of(line.begin(), line.end(),
                       [](char c) { return c == ' ' || c == '\t' || c == '\r'; });
}

}  // namespace

IpcSession::IpcSession(const JsonRpcDispatcher& dispatcher, std::size_t max_request_bytes)
    : dispatcher_(dispatcher), lines_(max_request_bytes) {}

std::string IpcSession::on_bytes(std::string_view bytes) {
    std::string out;
    if (should_close_) return out;

    for (const auto& line : lines_.push(bytes)) {
        if (is_blank(line)) continue;
        if (auto response = dispatcher_.handle(line)) {
            out += *response;
            out += '\n';
        }
    }

    if (lines_.overflowed()) {
        out += make_error_response(rpc_error::invalid_request, "Request too large");
        out += '\n';
        should_close_ = true;
    }
    return out;
}

}  // namespace edgecross::core
