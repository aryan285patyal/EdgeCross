#pragma once

#include <vector>

#include "edgecross/core/monitor.hpp"

namespace edgecross::platform {

// The monitors of the Windows desktop as they are now, in physical pixels like
// the mouse hook uses, named "DISPLAY1" and so on.
[[nodiscard]] std::vector<core::Monitor> read_monitors();

}  // namespace edgecross::platform
