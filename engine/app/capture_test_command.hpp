#pragma once

#include <span>

namespace edgecross::app {

// `edgecross-engine --capture-test [--seconds N]`: captures this PC's keyboard
// and mouse for N seconds so a person can try remote mode (Ctrl+Alt+F12).
// Prints event counts only, never which keys were pressed. Returns an exit code.
int capture_test_command(std::span<char* const> args);

}  // namespace edgecross::app
