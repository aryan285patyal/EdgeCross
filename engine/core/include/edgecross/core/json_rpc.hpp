#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "edgecross/core/problem.hpp"

namespace edgecross::core {

// Standard JSON-RPC 2.0 error codes.
namespace rpc_error {
inline constexpr int parse_error = -32700;
inline constexpr int invalid_request = -32600;
inline constexpr int method_not_found = -32601;
inline constexpr int invalid_params = -32602;
inline constexpr int internal_error = -32603;
}  // namespace rpc_error

// Thrown by a method handler to send a specific JSON-RPC error back.
class JsonRpcError : public std::runtime_error {
public:
    JsonRpcError(int code, const std::string& message)
        : std::runtime_error(message), code_(code) {}
    [[nodiscard]] int code() const noexcept { return code_; }

private:
    int code_;
};

// Dispatches JSON-RPC 2.0 requests (one JSON object per line) to registered
// methods. This is the engine's local API used by the UI.
class JsonRpcDispatcher {
public:
    using Method = std::function<nlohmann::json(const nlohmann::json& params)>;

    void register_method(std::string name, Method method);

    // Handles one request line and returns the response line (no trailing
    // newline). Returns std::nullopt for notifications (requests without "id").
    [[nodiscard]] std::optional<std::string> handle(std::string_view request_line) const;

private:
    std::map<std::string, Method, std::less<>> methods_;
};

// Builds an error response that is not tied to a request ("id": null).
[[nodiscard]] std::string make_error_response(int code, std::string_view message);

// Facts about the running engine, reported by "engine.status".
struct EngineInfo {
    std::string version;
    // More fields for "engine.status", such as the link and its problem. May be empty.
    std::function<nlohmann::json()> details = {};
    // Runs "problem.fix" with the action the problem offers. May be empty:
    // then the method does not exist.
    std::function<void(FixAction)> fix = {};
};

// Registers "engine.prove": the answer to {"nonce": "<hex>"} is
// {"proof": hex(HMAC-SHA-256(secret, "EdgeCross local API|" + nonce))}. Only
// the user can read the secret, so a program of another user that took the
// engine's pipe name cannot answer (docs/ipc.md).
void register_proof_method(JsonRpcDispatcher& dispatcher, std::vector<std::uint8_t> secret);

// Registers the engine's built-in methods ("engine.status", "problem.fix";
// docs/ipc.md).
void register_engine_methods(JsonRpcDispatcher& dispatcher, EngineInfo info);

}  // namespace edgecross::core
