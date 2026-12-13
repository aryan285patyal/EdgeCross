#pragma once

#include <span>

namespace edgecross::app {

// `edgecross-engine --inject-test [options]`: asks GNOME for remote control
// and injects a short scripted sequence (move, click, scroll, type) so a
// person can check that input injection works. Returns an exit code.
int inject_test_command(std::span<char* const> args);

}  // namespace edgecross::app
