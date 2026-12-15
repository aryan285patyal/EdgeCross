#pragma once

#include <memory>

#include "edgecross/core/tray.hpp"

namespace edgecross::platform {

// Puts an icon in the top bar as a StatusNotifierItem, over the session bus.
// GNOME shows those with the AppIndicator extension, which Ubuntu includes; if
// it starts later, or again, the icon appears then.
//
// Throws std::runtime_error if there is no session bus.
[[nodiscard]] std::unique_ptr<core::Tray> make_tray(core::Tray::ActionHandler on_action);

}  // namespace edgecross::platform
