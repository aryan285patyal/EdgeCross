#include "edgecross/platform/evdev_keymap.hpp"

#include <gtest/gtest.h>
#include <linux/input-event-codes.h>

#include <string>

using namespace edgecross;
using platform::evdev_button_code;
using platform::evdev_key_code;

TEST(EvdevKeymap, Letters) {
    EXPECT_EQ(evdev_key_code(core::hid::a), KEY_A);
    EXPECT_EQ(evdev_key_code(0x1D), KEY_Z);
}

TEST(EvdevKeymap, DigitsAndZero) {
    EXPECT_EQ(evdev_key_code(core::hid::digit_1), KEY_1);
    EXPECT_EQ(evdev_key_code(core::hid::digit_0), KEY_0);
}

TEST(EvdevKeymap, EditingAndNavigationKeys) {
    EXPECT_EQ(evdev_key_code(core::hid::enter), KEY_ENTER);
    EXPECT_EQ(evdev_key_code(core::hid::escape), KEY_ESC);
    EXPECT_EQ(evdev_key_code(0x4C), KEY_DELETE);
    EXPECT_EQ(evdev_key_code(0x52), KEY_UP);
}

TEST(EvdevKeymap, FunctionKeys) {
    EXPECT_EQ(evdev_key_code(0x3A), KEY_F1);
    EXPECT_EQ(evdev_key_code(0x45), KEY_F12);
    EXPECT_EQ(evdev_key_code(0x73), KEY_F24);
}

TEST(EvdevKeymap, Modifiers) {
    EXPECT_EQ(evdev_key_code(core::hid::left_shift), KEY_LEFTSHIFT);
    EXPECT_EQ(evdev_key_code(core::hid::right_alt), KEY_RIGHTALT);
    EXPECT_EQ(evdev_key_code(core::hid::right_meta), KEY_RIGHTMETA);
}

TEST(EvdevKeymap, UnknownUsagesHaveNoCode) {
    EXPECT_EQ(evdev_key_code(0x00), std::nullopt);  // "no event"
    EXPECT_EQ(evdev_key_code(0xA5), std::nullopt);  // reserved
    EXPECT_EQ(evdev_key_code(0xFFFF), std::nullopt);
}

TEST(EvdevKeymap, EveryKeyTheUsLayoutTypistUsesIsMapped) {
    std::string printable = "\n\t";
    for (char c = ' '; c <= '~'; ++c) printable += c;
    for (const auto& stroke : core::us_layout_keystrokes(printable)) {
        EXPECT_TRUE(evdev_key_code(stroke.usage).has_value()) << "usage " << stroke.usage;
    }
    EXPECT_TRUE(evdev_key_code(core::hid::left_shift).has_value());
}

TEST(EvdevKeymap, MouseButtons) {
    EXPECT_EQ(evdev_button_code(core::MouseButton::left), static_cast<std::uint32_t>(BTN_LEFT));
    EXPECT_EQ(evdev_button_code(core::MouseButton::right), static_cast<std::uint32_t>(BTN_RIGHT));
    EXPECT_EQ(evdev_button_code(core::MouseButton::middle), static_cast<std::uint32_t>(BTN_MIDDLE));
    EXPECT_EQ(evdev_button_code(core::MouseButton::back), static_cast<std::uint32_t>(BTN_SIDE));
    EXPECT_EQ(evdev_button_code(core::MouseButton::forward), static_cast<std::uint32_t>(BTN_EXTRA));
}
