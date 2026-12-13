#pragma once

// edgecross-engine exit codes (documented in docs/ipc.md and
// docs/linux-injection.md; the UI's integration tests rely on them).
namespace edgecross::app::exit_code {
inline constexpr int ok = 0;
inline constexpr int error = 1;
inline constexpr int already_running = 2;
inline constexpr int permission_denied = 3;   // --inject-test: the prompt was declined
inline constexpr int session_closed = 4;      // --inject-test: sharing was stopped
inline constexpr int injection_unavailable = 5;  // --inject-test: no portal / EIS / devices
inline constexpr int usage = 64;
}  // namespace edgecross::app::exit_code
