#include "edgecross/core/hotkey.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

using namespace edgecross::core;

TEST(ParseHotkey, ReadsModifiersAndKeys) {
    EXPECT_EQ(parse_hotkey("Ctrl+Alt+2"), (Hotkey{true, true, false, false, hid::digit_1 + 1}));
    EXPECT_EQ(parse_hotkey("ctrl+alt+f12"), default_remote_hotkey);
    EXPECT_EQ(parse_hotkey("Shift+Win+A"), (Hotkey{false, false, true, true, hid::a}));
    EXPECT_EQ(parse_hotkey("Alt+0").key, hid::digit_0);
    EXPECT_EQ(parse_hotkey("Alt+F1").key, hid::f1);
    EXPECT_EQ(parse_hotkey("Alt+F13").key, hid::f13);
    EXPECT_EQ(parse_hotkey("Alt+F23").key, hid::f23);
    EXPECT_EQ(parse_hotkey("Alt+F24").key, hid::f24);
}

TEST(ParseHotkey, RefusesAnythingElse) {
    for (const char* text : {"", "+", "A", "F5", "Ctrl", "Ctrl+", "Ctrl+Alt", "Super+A", "Ctrl+F25", "Ctrl+F0",
                             "Ctrl+F1x", "Ctrl+Enter", "Ctrl + A", "Ctrl+A+B"}) {
        EXPECT_THROW((void)parse_hotkey(text), std::invalid_argument) << text;
    }
}
