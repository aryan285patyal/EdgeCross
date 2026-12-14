#pragma once

#include <functional>
#include <memory>

#include "edgecross/core/tray.hpp"

namespace edgecross::platform {

// Puts an icon in the notification area. A click opens the settings, a right
// click the menu. `on_session_end` is called when Windows signs the user out or
// shuts down; the process ends as soon as it returns.
//
// Throws std::system_error if Windows refuses. If only the task bar is missing
// (it starts later, or crashed), the icon appears as soon as it is there.
[[nodiscard]] std::unique_ptr<core::Tray> make_tray(core::Tray::ActionHandler on_action,
                                                    std::function<void()> on_session_end);

}  // namespace edgecross::platform
