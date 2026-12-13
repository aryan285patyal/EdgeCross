#include "edgecross/core/input.hpp"

#include <stdexcept>
#include <string>

namespace edgecross::core {

namespace {

// Punctuation keys on a US layout: unshifted and shifted character per key.
struct PunctuationKey {
    char plain;
    char shifted;
    HidUsage usage;
};

constexpr PunctuationKey punctuation_keys[] = {
    {'-', '_', hid::minus},          {'=', '+', hid::equal},
    {'[', '{', hid::left_bracket},   {']', '}', hid::right_bracket},
    {'\\', '|', hid::backslash},     {';', ':', hid::semicolon},
    {'\'', '"', hid::apostrophe},    {'`', '~', hid::grave},
    {',', '<', hid::comma},          {'.', '>', hid::period},
    {'/', '?', hid::slash},
};

// Shifted characters of the digit row, in key order 1..9, 0.
constexpr std::string_view shifted_digit_row = "!@#$%^&*()";

KeyStroke keystroke_for(char c) {
    if (c >= 'a' && c <= 'z') return {static_cast<HidUsage>(hid::a + (c - 'a')), false};
    if (c >= 'A' && c <= 'Z') return {static_cast<HidUsage>(hid::a + (c - 'A')), true};
    if (c >= '1' && c <= '9') return {static_cast<HidUsage>(hid::digit_1 + (c - '1')), false};
    if (c == '0') return {hid::digit_0, false};
    if (const auto pos = shifted_digit_row.find(c); pos != std::string_view::npos) {
        return {static_cast<HidUsage>(hid::digit_1 + pos), true};
    }
    if (c == ' ') return {hid::space, false};
    if (c == '\n') return {hid::enter, false};
    if (c == '\t') return {hid::tab, false};
    for (const auto& key : punctuation_keys) {
        if (c == key.plain) return {key.usage, false};
        if (c == key.shifted) return {key.usage, true};
    }
    throw std::invalid_argument("cannot type character code " +
                                std::to_string(static_cast<unsigned char>(c)) +
                                " with a US keyboard layout");
}

}  // namespace

std::vector<KeyStroke> us_layout_keystrokes(std::string_view text) {
    std::vector<KeyStroke> strokes;
    strokes.reserve(text.size());
    for (char c : text) strokes.push_back(keystroke_for(c));
    return strokes;
}

void type_text(InputSink& sink, std::string_view text) {
    for (const KeyStroke& stroke : us_layout_keystrokes(text)) {  // validates before typing
        if (stroke.shift) sink.key(hid::left_shift, true);
        sink.key(stroke.usage, true);
        sink.key(stroke.usage, false);
        if (stroke.shift) sink.key(hid::left_shift, false);
    }
}

}  // namespace edgecross::core
