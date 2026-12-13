#pragma once

#include <span>

namespace edgecross::app {

// `edgecross-engine --link <file>`: connects this PC with the one described in
// the link file (docs/link.md) and shares the keyboard and mouse: Windows
// sends, Linux receives. Runs until it is stopped. Returns an exit code.
int link_command(std::span<char* const> args);

}  // namespace edgecross::app
