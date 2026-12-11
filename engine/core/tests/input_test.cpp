#include "edgecross/core/input.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

#include "fake_input_sink.hpp"

using namespace edgecross::core;
using edgecross::core::testing::FakeInputSink;
using Strokes = std::vector<KeyStroke>;

TEST(UsLayoutKeystrokes, LowercaseLettersNeedNoShift) {
    EXPECT_EQ(us_layout_keystrokes("az"), (Strokes{{0x04, false}, {0x1D, false}}));
}

TEST(UsLayoutKeystrokes, UppercaseLettersUseShift) {
    EXPECT_EQ(us_layout_keystrokes("AZ"), (Strokes{{0x04, true}, {0x1D, true}}));
}

TEST(UsLayoutKeystrokes, Digits) {
    EXPECT_EQ(us_layout_keystrokes("190"),
              (Strokes{{hid::digit_1, false}, {0x26, false}, {hid::digit_0, false}}));
}

TEST(UsLayoutKeystrokes, ShiftedDigitRowSymbols) {
    EXPECT_EQ(us_layout_keystrokes("!@#$%^&*()"),
              (Strokes{{0x1E, true}, {0x1F, true}, {0x20, true}, {0x21, true}, {0x22, true},
                       {0x23, true}, {0x24, true}, {0x25, true}, {0x26, true}, {0x27, true}}));
}

TEST(UsLayoutKeystrokes, PunctuationKeysAndTheirShiftedForms) {
    EXPECT_EQ(us_layout_keystrokes("-_=+[{]}\\|;:'\"`~,<.>/?"),
              (Strokes{{hid::minus, false}, {hid::minus, true},
                       {hid::equal, false}, {hid::equal, true},
                       {hid::left_bracket, false}, {hid::left_bracket, true},
                       {hid::right_bracket, false}, {hid::right_bracket, true},
                       {hid::backslash, false}, {hid::backslash, true},
                       {hid::semicolon, false}, {hid::semicolon, true},
                       {hid::apostrophe, false}, {hid::apostrophe, true},
                       {hid::grave, false}, {hid::grave, true},
                       {hid::comma, false}, {hid::comma, true},
                       {hid::period, false}, {hid::period, true},
                       {hid::slash, false}, {hid::slash, true}}));
}

TEST(UsLayoutKeystrokes, WhitespaceKeys) {
    EXPECT_EQ(us_layout_keystrokes(" \n\t"),
              (Strokes{{hid::space, false}, {hid::enter, false}, {hid::tab, false}}));
}

TEST(UsLayoutKeystrokes, RejectsCharactersOutsidePrintableAscii) {
    EXPECT_THROW((void)us_layout_keystrokes("caf\xC3\xA9"), std::invalid_argument);
    EXPECT_THROW((void)us_layout_keystrokes(std::string(1, '\x07')), std::invalid_argument);
}

TEST(TypeText, PressesAndReleasesEachKey) {
    FakeInputSink sink;
    type_text(sink, "ab");
    EXPECT_EQ(sink.calls, (std::vector<std::string>{"key 0x04 down", "key 0x04 up",
                                                    "key 0x05 down", "key 0x05 up"}));
}

TEST(TypeText, HoldsShiftAroundShiftedCharacters) {
    FakeInputSink sink;
    type_text(sink, "A");
    EXPECT_EQ(sink.calls, (std::vector<std::string>{"key 0xE1 down", "key 0x04 down",
                                                    "key 0x04 up", "key 0xE1 up"}));
}

TEST(TypeText, ValidatesTheWholeTextBeforeTypingAnything) {
    FakeInputSink sink;
    EXPECT_THROW(type_text(sink, "ok\xC3\xA9"), std::invalid_argument);
    EXPECT_TRUE(sink.calls.empty());
}
