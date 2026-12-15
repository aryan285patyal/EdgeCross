#pragma once

#include <span>

namespace edgecross::app {

// `edgecross-engine --autostart on|off|status`: whether this program starts
// when the user signs in. Returns an exit code.
int autostart_command(std::span<char* const> args);

}  // namespace edgecross::app
