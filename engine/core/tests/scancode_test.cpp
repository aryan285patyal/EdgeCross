#include "edgecross/core/scancode.hpp"

#include <gtest/gtest.h>

#include <string>

using namespace edgecross::core;

TEST(Scancode, LettersFollowTheQwertyRows) {
    EXPECT_EQ(hid_usage_from_scancode(0x10, false), HidUsage{0x14});  // Q
    EXPECT_EQ(hid_usage_from_scancode(0x1E, false), hid::a);
    EXPECT_EQ(hid_usage_from_scancode(0x2C, false), HidUsage{0x1D});  // Z
    EXPECT_EQ(hid_usage_from_scancode(0x32, false), HidUsage{0x10});  // M
}

TEST(Scancode, DigitRow) {
    EXPECT_EQ(hid_usage_from_scancode(0x02, false), hid::digit_1);
    EXPECT_EQ(hid_usage_from_scancode(0x0B, false), hid::digit_0);
}

TEST(Scancode, FunctionKeys) {
    EXPECT_EQ(hid_usage_from_scancode(0x3B, false), hid::f1);
    EXPECT_EQ(hid_usage_from_scancode(0x58, false), hid::f12);
    EXPECT_EQ(hid_usage_from_scancode(0x6E, false), hid::f23);
    EXPECT_EQ(hid_usage_from_scancode(0x76, false), hid::f24);
}

TEST(Scancode, ExtendedPrefixSelectsTheOtherKey) {
    EXPECT_EQ(hid_usage_from_scancode(0x1D, false), hid::left_ctrl);
    EXPECT_EQ(hid_usage_from_scancode(0x1D, true), hid::right_ctrl);
    EXPECT_EQ(hid_usage_from_scancode(0x38, false), hid::left_alt);
    EXPECT_EQ(hid_usage_from_scancode(0x38, true), hid::right_alt);
    EXPECT_EQ(hid_usage_from_scancode(0x1C, false), hid::enter);
    EXPECT_EQ(hid_usage_from_scancode(0x1C, true), hid::keypad_enter);
    EXPECT_EQ(hid_usage_from_scancode(0x4B, false), HidUsage{0x5C});  // keypad 4
    EXPECT_EQ(hid_usage_from_scancode(0x4B, true), hid::left_arrow);
    EXPECT_EQ(hid_usage_from_scancode(0x53, true), hid::delete_forward);
}

TEST(Scancode, WindowsAndMenuKeys) {
    EXPECT_EQ(hid_usage_from_scancode(0x5B, true), hid::left_meta);
    EXPECT_EQ(hid_usage_from_scancode(0x5C, true), hid::right_meta);
    EXPECT_EQ(hid_usage_from_scancode(0x5D, true), HidUsage{0x65});  // application / menu
}

TEST(Scancode, PauseNumLockAndPrintScreenQuirks) {
    EXPECT_EQ(hid_usage_from_scancode(0x45, false), hid::pause);
    EXPECT_EQ(hid_usage_from_scancode(0x45, true), hid::num_lock);
    EXPECT_EQ(hid_usage_from_scancode(0x46, true), hid::pause);  // Ctrl+Pause = Break
    EXPECT_EQ(hid_usage_from_scancode(0x46, false), hid::scroll_lock);
    EXPECT_EQ(hid_usage_from_scancode(0x37, true), hid::print_screen);
    EXPECT_EQ(hid_usage_from_scancode(0x54, false), hid::print_screen);  // Alt+PrintScreen = SysRq
}

TEST(Scancode, IsoAndJapaneseKeys) {
    EXPECT_EQ(hid_usage_from_scancode(0x56, false), HidUsage{0x64});  // ISO key next to left Shift
    EXPECT_EQ(hid_usage_from_scancode(0x73, false), HidUsage{0x87});  // Ro
    EXPECT_EQ(hid_usage_from_scancode(0x7D, false), HidUsage{0x89});  // Yen
}

TEST(Scancode, FakeShiftsAndUnknownCodesAreNotKeys) {
    EXPECT_EQ(hid_usage_from_scancode(0x2A, true), std::nullopt);
    EXPECT_EQ(hid_usage_from_scancode(0x36, true), std::nullopt);
    EXPECT_EQ(hid_usage_from_scancode(0x00, false), std::nullopt);
    EXPECT_EQ(hid_usage_from_scancode(0x7F, true), std::nullopt);
    EXPECT_EQ(hid_usage_from_scancode(0x1234, false), std::nullopt);
}

TEST(Scancode, EveryKeyOfTheUsLayoutHasAScancode) {
    std::string printable = "\n\t";
    for (char c = ' '; c <= '~'; ++c) printable += c;
    for (const KeyStroke& stroke : us_layout_keystrokes(printable)) {
        bool found = false;
        for (std::uint16_t code = 0; code < 0x100 && !found; ++code) {
            found = hid_usage_from_scancode(code, false) == stroke.usage;
        }
        EXPECT_TRUE(found) << "no scan code for usage " << stroke.usage;
    }
}
