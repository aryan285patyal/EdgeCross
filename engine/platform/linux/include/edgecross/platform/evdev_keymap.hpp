#pragma once

#include <cstdint>
#include <optional>

#include "edgecross/core/input.hpp"

namespace edgecross::platform {

// Linux evdev key code (KEY_* in linux/input-event-codes.h) for a physical
// key, or nullopt if the key has no evdev equivalent.
[[nodiscard]] std::optional<std::uint32_t> evdev_key_code(core::HidUsage usage);

// Linux evdev button code (BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA).
[[nodiscard]] std::uint32_t evdev_button_code(core::MouseButton button);

}  // namespace edgecross::platform
