#pragma once

#include <vector>

#include "edgecross/core/monitor.hpp"

namespace edgecross::platform {

// The monitors of the GNOME desktop as they are now, in the logical pixels
// that PortalInjector::move_to() takes, named after their connectors, such as
// "DP-1". Empty if GNOME does not answer.
[[nodiscard]] std::vector<core::Monitor> read_monitors();

}  // namespace edgecross::platform
