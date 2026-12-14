#include "edgecross/platform/evdev_keymap.hpp"

#include <linux/input-event-codes.h>

#include <array>

namespace edgecross::platform {

namespace {

// HID Keyboard/Keypad page usage -> evdev key code, following the kernel's own
// table in drivers/hid/hid-input.c. 0 means "no key".
constexpr std::array<std::uint16_t, 0xE8> make_table() {
    std::array<std::uint16_t, 0xE8> t{};
    constexpr std::uint16_t letters[] = {
        KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
        KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
    for (std::size_t i = 0; i < 26; ++i) t[0x04 + i] = letters[i];

    constexpr std::uint16_t digits[] = {KEY_1, KEY_2, KEY_3, KEY_4, KEY_5,
                                        KEY_6, KEY_7, KEY_8, KEY_9, KEY_0};
    for (std::size_t i = 0; i < 10; ++i) t[0x1E + i] = digits[i];

    t[0x28] = KEY_ENTER;      t[0x29] = KEY_ESC;        t[0x2A] = KEY_BACKSPACE;
    t[0x2B] = KEY_TAB;        t[0x2C] = KEY_SPACE;      t[0x2D] = KEY_MINUS;
    t[0x2E] = KEY_EQUAL;      t[0x2F] = KEY_LEFTBRACE;  t[0x30] = KEY_RIGHTBRACE;
    t[0x31] = KEY_BACKSLASH;  t[0x32] = KEY_BACKSLASH;  // 0x32: non-US '#', same key position
    t[0x33] = KEY_SEMICOLON;  t[0x34] = KEY_APOSTROPHE; t[0x35] = KEY_GRAVE;
    t[0x36] = KEY_COMMA;      t[0x37] = KEY_DOT;        t[0x38] = KEY_SLASH;
    t[0x39] = KEY_CAPSLOCK;

    constexpr std::uint16_t f1_to_f12[] = {KEY_F1, KEY_F2, KEY_F3, KEY_F4,  KEY_F5,  KEY_F6,
                                           KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12};
    for (std::size_t i = 0; i < 12; ++i) t[0x3A + i] = f1_to_f12[i];

    t[0x46] = KEY_SYSRQ;      t[0x47] = KEY_SCROLLLOCK; t[0x48] = KEY_PAUSE;
    t[0x49] = KEY_INSERT;     t[0x4A] = KEY_HOME;       t[0x4B] = KEY_PAGEUP;
    t[0x4C] = KEY_DELETE;     t[0x4D] = KEY_END;        t[0x4E] = KEY_PAGEDOWN;
    t[0x4F] = KEY_RIGHT;      t[0x50] = KEY_LEFT;       t[0x51] = KEY_DOWN;
    t[0x52] = KEY_UP;         t[0x53] = KEY_NUMLOCK;    t[0x54] = KEY_KPSLASH;
    t[0x55] = KEY_KPASTERISK; t[0x56] = KEY_KPMINUS;    t[0x57] = KEY_KPPLUS;
    t[0x58] = KEY_KPENTER;

    constexpr std::uint16_t keypad[] = {KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5,
                                        KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9, KEY_KP0};
    for (std::size_t i = 0; i < 10; ++i) t[0x59 + i] = keypad[i];

    t[0x63] = KEY_KPDOT;      t[0x64] = KEY_102ND;      t[0x65] = KEY_COMPOSE;
    t[0x66] = KEY_POWER;      t[0x67] = KEY_KPEQUAL;

    constexpr std::uint16_t f13_to_f24[] = {KEY_F13, KEY_F14, KEY_F15, KEY_F16, KEY_F17, KEY_F18,
                                            KEY_F19, KEY_F20, KEY_F21, KEY_F22, KEY_F23, KEY_F24};
    for (std::size_t i = 0; i < 12; ++i) t[core::hid::f13 + i] = f13_to_f24[i];

    // International keys (Japanese, Korean layouts).
    t[0x87] = KEY_RO;         t[0x88] = KEY_KATAKANAHIRAGANA; t[0x89] = KEY_YEN;
    t[0x8A] = KEY_HENKAN;     t[0x8B] = KEY_MUHENKAN;         t[0x8C] = KEY_KPJPCOMMA;
    t[0x90] = KEY_HANGEUL;    t[0x91] = KEY_HANJA;

    t[0xE0] = KEY_LEFTCTRL;   t[0xE1] = KEY_LEFTSHIFT;  t[0xE2] = KEY_LEFTALT;
    t[0xE3] = KEY_LEFTMETA;   t[0xE4] = KEY_RIGHTCTRL;  t[0xE5] = KEY_RIGHTSHIFT;
    t[0xE6] = KEY_RIGHTALT;   t[0xE7] = KEY_RIGHTMETA;
    return t;
}

constexpr auto hid_to_evdev = make_table();

}  // namespace

std::optional<std::uint32_t> evdev_key_code(core::HidUsage usage) {
    if (usage >= hid_to_evdev.size() || hid_to_evdev[usage] == 0) return std::nullopt;
    return hid_to_evdev[usage];
}

std::uint32_t evdev_button_code(core::MouseButton button) {
    switch (button) {
        case core::MouseButton::left: return BTN_LEFT;
        case core::MouseButton::right: return BTN_RIGHT;
        case core::MouseButton::middle: return BTN_MIDDLE;
        case core::MouseButton::back: return BTN_SIDE;
        case core::MouseButton::forward: return BTN_EXTRA;
    }
    return BTN_LEFT;
}

}  // namespace edgecross::platform
