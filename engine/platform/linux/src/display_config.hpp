#pragma once

#include <glib.h>

#include <vector>

#include "edgecross/core/monitor.hpp"

namespace edgecross::platform {

// Replies of org.gnome.Mutter.DisplayConfig. GetCurrentState has the connected
// screens with their modes, and the logical monitors (parts of the desktop) with
// the screens that show them. The older GetResources is only needed for the
// physical sizes; it leaves out virtual screens.
inline constexpr const char* display_state_type = "(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})";
inline constexpr const char* display_resources_type = "(ua(uxiiiiiuaua{sv})a(uxiausauaua{sv})a(uxuudu)ii)";

// `resources` may be nullptr: then the physical sizes are worked out.
[[nodiscard]] std::vector<core::Monitor> monitors_from_display_config(GVariant* state, GVariant* resources);

}  // namespace edgecross::platform
