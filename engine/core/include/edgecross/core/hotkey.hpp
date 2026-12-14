#pragma once

#include <string_view>

#include "edgecross/core/input.hpp"

namespace edgecross::core {

// A key combination. A modifier flag means "left or right" of that modifier.
struct Hotkey {
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool meta = false;
    HidUsage key = 0;
    friend bool operator==(const Hotkey&, const Hotkey&) = default;
};

// Switches between this device and the other one: Ctrl+Alt+F12. Works without a
// layout and while the cursor is locked to a screen, so it is always a way back.
inline constexpr Hotkey default_remote_hotkey{true, true, false, false, hid::f12};

// Reads a combination such as "Ctrl+Alt+2": one or more of Ctrl, Alt, Shift and
// Win, then a letter, a digit or F1 to F24. Throws std::invalid_argument.
[[nodiscard]] Hotkey parse_hotkey(std::string_view text);

}  // namespace edgecross::core
