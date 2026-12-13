#include "edgecross/core/frame.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace edgecross::core;
using Frames = std::vector<std::string>;

TEST(Frame, StartsWithTheLengthInBigEndian) {
    EXPECT_EQ(encode_frame("abc"), std::string("\0\0\0\3abc", 7));
    EXPECT_EQ(encode_frame(std::string(258, 'x')).substr(0, 4), std::string("\0\0\1\2", 4));
}

TEST(FrameDecoder, ReturnsSeveralFramesFromOneRead) {
    FrameDecoder decoder(100);
    EXPECT_EQ(decoder.push(encode_frame("one") + encode_frame("") + encode_frame("three")),
              (Frames{"one", "", "three"}));
}

TEST(FrameDecoder, PutsFramesSplitAcrossReadsBackTogether) {
    FrameDecoder decoder(100);
    Frames frames;
    for (char c : encode_frame("hello") + encode_frame("you")) {
        for (auto& frame : decoder.push(std::string_view(&c, 1))) frames.push_back(frame);
    }
    EXPECT_EQ(frames, (Frames{"hello", "you"}));
}

TEST(FrameDecoder, RejectsAFrameOverTheLimitBeforeItArrives) {
    FrameDecoder decoder(10);
    EXPECT_TRUE(decoder.push(encode_frame(std::string(11, 'x')).substr(0, 4)).empty());
    EXPECT_TRUE(decoder.overflowed());
    EXPECT_TRUE(decoder.push(encode_frame("ok")).empty());  // stays broken
}

TEST(FrameDecoder, AcceptsAFrameOfExactlyTheLimit) {
    FrameDecoder decoder(10);
    EXPECT_EQ(decoder.push(encode_frame(std::string(10, 'x'))).size(), 1u);
    EXPECT_FALSE(decoder.overflowed());
}
