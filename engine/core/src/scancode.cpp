#include "edgecross/core/scancode.hpp"

#include <array>

namespace edgecross::core {

namespace {

// Set 1 make code -> HID usage, without and with the E0 prefix. 0 = not a key.
struct ScancodeTables {
    std::array<HidUsage, 0x100> plain{};
    std::array<HidUsage, 0x100> extended{};
};

constexpr ScancodeTables make_tables() {
    ScancodeTables t;
    auto& p = t.plain;
    p[0x01] = hid::escape;
    for (int i = 0; i < 9; ++i) p[0x02 + i] = static_cast<HidUsage>(hid::digit_1 + i);  // 1..9
    p[0x0B] = hid::digit_0;
    p[0x0C] = hid::minus;      p[0x0D] = hid::equal;         p[0x0E] = hid::backspace;
    p[0x0F] = hid::tab;

    // Letter rows, in key order, as HID letters (a = 0x04 ... z = 0x1D).
    constexpr char top[] = "qwertyuiop";
    constexpr char middle[] = "asdfghjkl";
    constexpr char bottom[] = "zxcvbnm";
    for (int i = 0; i < 10; ++i) p[0x10 + i] = static_cast<HidUsage>(hid::a + (top[i] - 'a'));
    for (int i = 0; i < 9; ++i) p[0x1E + i] = static_cast<HidUsage>(hid::a + (middle[i] - 'a'));
    for (int i = 0; i < 7; ++i) p[0x2C + i] = static_cast<HidUsage>(hid::a + (bottom[i] - 'a'));

    p[0x1A] = hid::left_bracket;  p[0x1B] = hid::right_bracket;  p[0x1C] = hid::enter;
    p[0x1D] = hid::left_ctrl;     p[0x27] = hid::semicolon;      p[0x28] = hid::apostrophe;
    p[0x29] = hid::grave;         p[0x2A] = hid::left_shift;     p[0x2B] = hid::backslash;
    p[0x33] = hid::comma;         p[0x34] = hid::period;         p[0x35] = hid::slash;
    p[0x36] = hid::right_shift;   p[0x37] = 0x55;  /* keypad * */ p[0x38] = hid::left_alt;
    p[0x39] = hid::space;         p[0x3A] = hid::caps_lock;
    for (int i = 0; i < 10; ++i) p[0x3B + i] = static_cast<HidUsage>(hid::f1 + i);  // F1..F10
    p[0x45] = hid::pause;  // Windows reports Pause (E1 1D 45) as plain 0x45
    p[0x46] = hid::scroll_lock;

    // Keypad: 7 8 9 - 4 5 6 + 1 2 3 0 .
    constexpr HidUsage keypad[] = {0x5F, 0x60, 0x61, 0x56, 0x5C, 0x5D, 0x5E,
                                   0x57, 0x59, 0x5A, 0x5B, 0x62, 0x63};
    for (int i = 0; i < 13; ++i) p[0x47 + i] = keypad[i];

    p[0x54] = hid::print_screen;  // Alt+PrintScreen (SysRq)
    p[0x56] = 0x64;               // ISO key between left Shift and Z
    p[0x57] = static_cast<HidUsage>(hid::f1 + 10);  // F11
    p[0x58] = hid::f12;
    p[0x59] = 0x67;               // keypad =
    for (int i = 0; i < 11; ++i) p[0x64 + i] = static_cast<HidUsage>(hid::f13 + i);  // F13..F23
    p[0x76] = hid::f24;
    p[0x70] = 0x88;  // Katakana/Hiragana
    p[0x73] = 0x87;  // Ro
    p[0x79] = 0x8A;  // Henkan
    p[0x7B] = 0x8B;  // Muhenkan
    p[0x7D] = 0x89;  // Yen
    p[0xF1] = 0x91;  // Hanja
    p[0xF2] = 0x90;  // Hangul

    auto& e = t.extended;
    e[0x1C] = hid::keypad_enter;  e[0x1D] = hid::right_ctrl;  e[0x35] = 0x54;  // keypad /
    e[0x37] = hid::print_screen;  e[0x38] = hid::right_alt;   e[0x45] = hid::num_lock;
    e[0x46] = hid::pause;         // Ctrl+Pause (Break)
    e[0x47] = hid::home;          e[0x48] = 0x52;  /* up */   e[0x49] = 0x4B;  // page up
    e[0x4B] = hid::left_arrow;    e[0x4D] = hid::right_arrow; e[0x4F] = 0x4D;  // end
    e[0x50] = 0x51;  /* down */   e[0x51] = 0x4E;  /* page down */
    e[0x52] = hid::insert;        e[0x53] = hid::delete_forward;
    e[0x5B] = hid::left_meta;     e[0x5C] = hid::right_meta;  e[0x5D] = 0x65;  // menu
    e[0x5E] = 0x66;               // power
    // E0 2A / E0 36 are "fake shifts" around navigation keys: not keys.
    return t;
}

constexpr ScancodeTables tables = make_tables();

}  // namespace

std::optional<HidUsage> hid_usage_from_scancode(std::uint16_t scancode, bool extended) {
    if (scancode >= tables.plain.size()) return std::nullopt;
    const HidUsage usage = extended ? tables.extended[scancode] : tables.plain[scancode];
    if (usage == 0) return std::nullopt;
    return usage;
}

}  // namespace edgecross::core
