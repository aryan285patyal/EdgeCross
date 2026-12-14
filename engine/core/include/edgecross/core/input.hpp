#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <variant>
#include <vector>

namespace edgecross::core {

// A physical key, identified by its USB HID usage ID on the Keyboard/Keypad
// page (0x07). This is the wire format for keys (design decision D9): it names
// where a key sits on the keyboard, and the receiving machine's keyboard
// layout decides which character it produces.
using HidUsage = std::uint16_t;

namespace hid {
inline constexpr HidUsage a = 0x04;             // a..z are 0x04..0x1D
inline constexpr HidUsage digit_1 = 0x1E;       // 1..9 are 0x1E..0x26
inline constexpr HidUsage digit_0 = 0x27;
inline constexpr HidUsage enter = 0x28;
inline constexpr HidUsage escape = 0x29;
inline constexpr HidUsage backspace = 0x2A;
inline constexpr HidUsage tab = 0x2B;
inline constexpr HidUsage space = 0x2C;
inline constexpr HidUsage minus = 0x2D;
inline constexpr HidUsage equal = 0x2E;
inline constexpr HidUsage left_bracket = 0x2F;
inline constexpr HidUsage right_bracket = 0x30;
inline constexpr HidUsage backslash = 0x31;
inline constexpr HidUsage semicolon = 0x33;
inline constexpr HidUsage apostrophe = 0x34;
inline constexpr HidUsage grave = 0x35;
inline constexpr HidUsage comma = 0x36;
inline constexpr HidUsage period = 0x37;
inline constexpr HidUsage slash = 0x38;
inline constexpr HidUsage caps_lock = 0x39;
inline constexpr HidUsage f1 = 0x3A;            // F1..F12 are 0x3A..0x45
inline constexpr HidUsage f12 = 0x45;
inline constexpr HidUsage print_screen = 0x46;
inline constexpr HidUsage scroll_lock = 0x47;
inline constexpr HidUsage pause = 0x48;
inline constexpr HidUsage insert = 0x49;
inline constexpr HidUsage home = 0x4A;
inline constexpr HidUsage delete_forward = 0x4C;
inline constexpr HidUsage right_arrow = 0x4F;
inline constexpr HidUsage left_arrow = 0x50;
inline constexpr HidUsage num_lock = 0x53;
inline constexpr HidUsage keypad_enter = 0x58;
inline constexpr HidUsage f13 = 0x68;           // F13..F24 are 0x68..0x73
inline constexpr HidUsage f23 = 0x72;
inline constexpr HidUsage f24 = 0x73;
inline constexpr HidUsage left_ctrl = 0xE0;
inline constexpr HidUsage left_shift = 0xE1;
inline constexpr HidUsage left_alt = 0xE2;
inline constexpr HidUsage left_meta = 0xE3;
inline constexpr HidUsage right_ctrl = 0xE4;
inline constexpr HidUsage right_shift = 0xE5;
inline constexpr HidUsage right_alt = 0xE6;
inline constexpr HidUsage right_meta = 0xE7;
}  // namespace hid

enum class MouseButton { left, right, middle, back, forward };
inline constexpr std::size_t mouse_button_count = static_cast<std::size_t>(MouseButton::forward) + 1;

// Input captured on one machine, to be replayed on another.
struct KeyEvent {
    HidUsage usage;
    bool pressed;
    friend bool operator==(const KeyEvent&, const KeyEvent&) = default;
};
struct ButtonEvent {
    MouseButton button;
    bool pressed;
    friend bool operator==(const ButtonEvent&, const ButtonEvent&) = default;
};
// Pointer movement in pixels, after the capturing machine's acceleration (D16).
struct MotionEvent {
    int dx;
    int dy;
    friend bool operator==(const MotionEvent&, const MotionEvent&) = default;
};
// The pointer's new place on the controlled device, in that device's desktop
// pixels. Used instead of MotionEvent when the monitor layout is known.
struct PositionEvent {
    double x;
    double y;
    friend bool operator==(const PositionEvent&, const PositionEvent&) = default;
};
// Wheel movement in 1/120ths of a click (high-resolution wheels send less than
// 120). Positive dy scrolls down, positive dx scrolls right.
struct WheelEvent {
    int dx;
    int dy;
    friend bool operator==(const WheelEvent&, const WheelEvent&) = default;
};
inline constexpr int wheel_click = 120;
using InputEvent = std::variant<KeyEvent, ButtonEvent, MotionEvent, PositionEvent, WheelEvent>;

// Something that can produce input on this machine: the platform injectors
// (libei on Linux, later SendInput on Windows) and test fakes.
class InputSink {
public:
    virtual ~InputSink() = default;

    // Moves the pointer to (x, y) in desktop logical pixels. Throws
    // std::out_of_range if that is on no monitor.
    virtual void move_to(double x, double y) = 0;
    // Moves the pointer by (dx, dy) pixels from where it is.
    virtual void move_by(double dx, double dy) = 0;
    virtual void button(MouseButton button, bool pressed) = 0;
    // Scrolls in 1/120ths of a wheel click, like WheelEvent. Positive dy
    // scrolls down, positive dx scrolls right.
    virtual void scroll(int dx, int dy) = 0;
    // Throws std::invalid_argument if this machine has no such key.
    virtual void key(HidUsage usage, bool pressed) = 0;
};

// One key press needed to type a character on a US keyboard layout.
struct KeyStroke {
    HidUsage usage;
    bool shift;

    friend bool operator==(const KeyStroke&, const KeyStroke&) = default;
};

// Translates text into the physical keys that type it on a US layout:
// printable ASCII, '\n' and '\t'. Throws std::invalid_argument for anything
// else. (Used by the injection test; real input sends physical keys as-is.)
[[nodiscard]] std::vector<KeyStroke> us_layout_keystrokes(std::string_view text);

// Types `text` on `sink`, holding left Shift around shifted characters.
void type_text(InputSink& sink, std::string_view text);

}  // namespace edgecross::core
