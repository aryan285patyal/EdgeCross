#include "edgecross/core/line_buffer.hpp"

#include <gtest/gtest.h>

using edgecross::core::LineBuffer;
using Lines = std::vector<std::string>;

TEST(LineBuffer, ReturnsNothingUntilNewline) {
    LineBuffer buffer(100);
    EXPECT_EQ(buffer.push("hello"), Lines{});
}

TEST(LineBuffer, JoinsALineSplitAcrossChunks) {
    LineBuffer buffer(100);
    EXPECT_EQ(buffer.push("hel"), Lines{});
    EXPECT_EQ(buffer.push("lo\n"), Lines{"hello"});
}

TEST(LineBuffer, SplitsSeveralLinesInOneChunk) {
    LineBuffer buffer(100);
    EXPECT_EQ(buffer.push("a\nb\nc"), (Lines{"a", "b"}));
    EXPECT_EQ(buffer.push("\n"), Lines{"c"});
}

TEST(LineBuffer, StripsCarriageReturnBeforeNewline) {
    LineBuffer buffer(100);
    EXPECT_EQ(buffer.push("a\r\nb\n"), (Lines{"a", "b"}));
}

TEST(LineBuffer, KeepsEmptyLines) {
    LineBuffer buffer(100);
    EXPECT_EQ(buffer.push("\n\n"), (Lines{"", ""}));
}

TEST(LineBuffer, LineAtTheLimitIsAccepted) {
    LineBuffer buffer(5);
    EXPECT_EQ(buffer.push("12345\n"), Lines{"12345"});
    EXPECT_FALSE(buffer.overflowed());
}

TEST(LineBuffer, OverflowsWhenALineExceedsTheLimit) {
    LineBuffer buffer(5);
    EXPECT_EQ(buffer.push("123"), Lines{});
    EXPECT_EQ(buffer.push("456"), Lines{});
    EXPECT_TRUE(buffer.overflowed());
}

TEST(LineBuffer, IgnoresInputAfterOverflow) {
    LineBuffer buffer(3);
    EXPECT_EQ(buffer.push("12345\nok\n"), Lines{});
    EXPECT_TRUE(buffer.overflowed());
    EXPECT_EQ(buffer.push("ok\n"), Lines{});
}
