#pragma once

#include <cstdint>
#include <optional>

#include "edgecross/core/input.hpp"

namespace edgecross::core {

// The physical key for a PC keyboard scan code (set 1 make code, as Windows
// reports it in KBDLLHOOKSTRUCT::scanCode), where `extended` is the E0 prefix
// (LLKHF_EXTENDED). Returns nullopt for codes that are not keys, such as the
// "fake shift" codes some keyboards send around navigation keys.
//
// Windows quirks: Pause arrives as 0x45 without `extended` and Num Lock as
// 0x45 with it; Ctrl+Pause (Break) arrives as extended 0x46.
//
// Scan code set 1 is a PC hardware standard, not an OS API, so the table
// lives in core where it is unit-tested on every OS; the Windows capture code
// only passes the two hook fields in.
[[nodiscard]] std::optional<HidUsage> hid_usage_from_scancode(std::uint16_t scancode, bool extended);

}  // namespace edgecross::core
