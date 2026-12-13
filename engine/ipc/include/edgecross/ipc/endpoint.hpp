#pragma once

#include <string>
#include <string_view>

// Where the engine's local API listens. The UI computes the same path, so any
// change here must be mirrored in ui/src/main/endpoint.ts (see docs/ipc.md).
namespace edgecross::ipc {

// Makes a user name safe for a pipe name: ASCII letters, digits, '.', '_' and
// '-' are kept, every other UTF-16 code unit becomes '_'.
[[nodiscard]] std::string sanitize_user_name(std::u16string_view user_name);

// Windows: \\.\pipe\edgecross-engine-<sanitized user name>
[[nodiscard]] std::string windows_endpoint(std::u16string_view user_name);

// Linux: $XDG_RUNTIME_DIR/edgecross/engine.sock, or /tmp/edgecross-<uid>/engine.sock
// when XDG_RUNTIME_DIR is unset or empty.
[[nodiscard]] std::string linux_endpoint(std::string_view xdg_runtime_dir, unsigned long uid);

// The endpoint for the current user on the current OS.
[[nodiscard]] std::string default_endpoint();

}  // namespace edgecross::ipc
