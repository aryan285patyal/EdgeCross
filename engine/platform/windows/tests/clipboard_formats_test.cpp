#include "clipboard_formats.hpp"

#include <windows.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace edgecross::platform;

namespace {

template <class T>
std::string bytes(const T& value) {
    return std::string(reinterpret_cast<const char*>(&value), sizeof(value));
}

std::string bytes(std::initializer_list<std::uint8_t> values) { return std::string(values.begin(), values.end()); }

BITMAPINFOHEADER info_header(LONG width, LONG height, WORD bits, DWORD compression = BI_RGB) {
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = width;
    header.biHeight = height;
    header.biPlanes = 1;
    header.biBitCount = bits;
    header.biCompression = compression;
    return header;
}

BITMAPV5HEADER v5_header(LONG width, LONG height) {
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = width;
    header.bV5Height = height;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;
    return header;
}

// 3 x 2 with alpha: the odd width leaves padding at the end of the rows of
// most DIB formats.
const BgraImage translucent{3, 2, {10, 20, 30, 0,    40, 50, 60, 128,  70, 80, 90, 255,
                                   1,  2,  3,  64,   4,  5,  6,  200,  7,  8,  9,  255}};

const BgraImage opaque_colours{3, 2, {0,   0,   255, 255,  0, 255, 0, 255,  255, 0,   0,   255,
                                      255, 255, 255, 255,  0, 0,   0, 255,  128, 128, 128, 255}};

std::string rows_of(const BgraImage& image, bool from_bottom) {
    std::string rows;
    for (int y = 0; y < image.height; ++y) {
        const int row = from_bottom ? image.height - 1 - y : y;
        rows.append(reinterpret_cast<const char*>(image.pixels.data()) + row * image.width * 4,
                    static_cast<std::size_t>(image.width) * 4);
    }
    return rows;
}

int png_colour_type(std::string_view png) { return static_cast<std::uint8_t>(png[25]); }  // in IHDR

}  // namespace

TEST(ClipboardText, ReadingEndsLinesWithLfAndStopsAtTheZero) {
    EXPECT_EQ(text_from_clipboard(L"one\r\ntwo\r\n"), "one\ntwo\n");
    EXPECT_EQ(text_from_clipboard(std::wstring_view(L"kept\0dropped", 12)), "kept");
    EXPECT_EQ(text_from_clipboard(L"a\rb\nc\r"), "a\rb\nc\r");  // only pairs are changed
    EXPECT_EQ(text_from_clipboard(L""), "");
}

TEST(ClipboardText, ReadingGivesUtf8) {
    EXPECT_EQ(text_from_clipboard(L"héllo \U0001F600"), "h\xC3\xA9llo \xF0\x9F\x98\x80");
}

TEST(ClipboardText, WritingEndsLinesWithCrLf) {
    EXPECT_EQ(clipboard_text("one\ntwo\r\nthree\n"), L"one\r\ntwo\r\nthree\r\n");
    EXPECT_EQ(clipboard_text("\n\n"), L"\r\n\r\n");
    EXPECT_EQ(clipboard_text("h\xC3\xA9"), L"hé");
    EXPECT_EQ(clipboard_text(""), L"");
}

TEST(ClipboardText, SurvivesTheRoundTrip) {
    const std::string text = "first\nsecond\n\n\xF0\x9F\x98\x80 end";
    EXPECT_EQ(text_from_clipboard(clipboard_text(text)), text);
}

TEST(ClipboardSensitive, FollowsWhatPasswordManagersSet) {
    EXPECT_FALSE(is_sensitive(false, std::nullopt));
    EXPECT_TRUE(is_sensitive(true, std::nullopt));  // present at all
    EXPECT_TRUE(is_sensitive(false, bytes(DWORD{0})));
    EXPECT_FALSE(is_sensitive(false, bytes(DWORD{1})));
    EXPECT_TRUE(is_sensitive(true, bytes(DWORD{1})));
    EXPECT_TRUE(is_sensitive(false, std::string_view("\x01", 1)));  // too short to read
}

TEST(ClipboardImage, RecognisesPng) {
    EXPECT_TRUE(is_png(std::string_view("\x89PNG\r\n\x1A\n rest", 13)));
    EXPECT_FALSE(is_png("GIF89a"));
    EXPECT_FALSE(is_png(""));
}

TEST(ClipboardImage, ReadsABottomUpDibWithPaddedRows) {
    // 24 bits: each row has 9 bytes of pixels and 3 of padding. The bottom row comes first.
    const std::string dib = bytes(info_header(3, 2, 24)) +
                            bytes({255, 255, 255, 0, 0, 0, 128, 128, 128, 0xAB, 0xAB, 0xAB}) +
                            bytes({0, 0, 255, 0, 255, 0, 255, 0, 0, 0xAB, 0xAB, 0xAB});
    EXPECT_EQ(image_from_dib(dib), opaque_colours);
}

TEST(ClipboardImage, ReadsTopDownAndBottomUpDibsAlike) {
    EXPECT_EQ(image_from_dib(bytes(info_header(3, -2, 32)) + rows_of(translucent, false)), translucent);
    EXPECT_EQ(image_from_dib(bytes(info_header(3, 2, 32)) + rows_of(translucent, true)), translucent);
}

TEST(ClipboardImage, ReadsAlphaFromADibV5) {
    EXPECT_EQ(image_from_dib(bytes(v5_header(3, -2)) + rows_of(translucent, false)), translucent);
    EXPECT_EQ(image_from_dib(bytes(v5_header(3, 2)) + rows_of(translucent, true)), translucent);
}

TEST(ClipboardImage, TakesA32BitDibWithoutAlphaAsOpaque) {
    BgraImage unused_alpha = opaque_colours;
    for (std::size_t i = 3; i < unused_alpha.pixels.size(); i += 4) unused_alpha.pixels[i] = 0;
    EXPECT_EQ(image_from_dib(bytes(info_header(3, -2, 32)) + rows_of(unused_alpha, false)), opaque_colours);
}

TEST(ClipboardImage, ReadsMasksThatFollowAnOldHeader) {
    // Red in the lowest byte, no alpha.
    const std::string dib = bytes(info_header(1, 1, 32, BI_BITFIELDS)) + bytes(DWORD{0x000000FF}) +
                            bytes(DWORD{0x0000FF00}) + bytes(DWORD{0x00FF0000}) + bytes({10, 20, 30, 40});
    EXPECT_EQ(image_from_dib(dib), (BgraImage{1, 1, {30, 20, 10, 255}}));
}

TEST(ClipboardImage, ReadsMasksThatSomeProgramsRepeatAfterANewHeader) {
    const std::string dib = bytes(v5_header(3, -2)) + bytes(DWORD{0x00FF0000}) + bytes(DWORD{0x0000FF00}) +
                            bytes(DWORD{0x000000FF}) + rows_of(translucent, false);
    EXPECT_EQ(image_from_dib(dib), translucent);
}

TEST(ClipboardImage, Reads16BitPixels) {
    // 5-6-5 bits; 3 pixels of 2 bytes fill 6 bytes, padded to 8.
    const std::string dib = bytes(info_header(3, -1, 16, BI_BITFIELDS)) + bytes(DWORD{0xF800}) +
                            bytes(DWORD{0x07E0}) + bytes(DWORD{0x001F}) +
                            bytes({0x00, 0xF8, 0xE0, 0x07, 0x1F, 0x00, 0, 0});
    EXPECT_EQ(image_from_dib(dib), (BgraImage{3, 1, {0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255}}));
}

TEST(ClipboardImage, ReadsPalettes) {
    // 8 bits, 5 pixels padded to 8 bytes, 3 colours; index 3 is not in the palette.
    BITMAPINFOHEADER header = info_header(5, -1, 8);
    header.biClrUsed = 3;
    const std::string dib = bytes(header) + bytes({1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0}) +
                            bytes({0, 1, 2, 3, 2, 0xAB, 0xAB, 0xAB});
    EXPECT_EQ(image_from_dib(dib),
              (BgraImage{5, 1, {1, 2, 3, 255, 4, 5, 6, 255, 7, 8, 9, 255, 0, 0, 0, 255, 7, 8, 9, 255}}));

    // 1 bit, 10 pixels in 2 bytes, padded to 4.
    const std::string mono = bytes(info_header(10, -1, 1)) + bytes({0, 0, 0, 0, 255, 255, 255, 0}) +
                             bytes({0b1010'0000, 0b0100'0000, 0, 0});
    const std::optional<BgraImage> image = image_from_dib(mono);
    ASSERT_TRUE(image);
    std::vector<bool> white;
    for (std::size_t i = 0; i < image->pixels.size(); i += 4) white.push_back(image->pixels[i] == 255);
    EXPECT_EQ(white, (std::vector<bool>{true, false, true, false, false, false, false, false, false, true}));
}

TEST(ClipboardImage, RejectsDamagedOrUnsupportedDibs) {
    const std::string pixels = rows_of(translucent, false);
    EXPECT_FALSE(image_from_dib(""));
    EXPECT_FALSE(image_from_dib(bytes(info_header(3, -2, 32)).substr(0, 20)));
    EXPECT_FALSE(image_from_dib(bytes(info_header(3, -2, 32)) + pixels.substr(1)));  // one byte short
    EXPECT_FALSE(image_from_dib(bytes(info_header(0, -2, 32)) + pixels));
    EXPECT_FALSE(image_from_dib(bytes(info_header(3, 0, 32)) + pixels));
    EXPECT_FALSE(image_from_dib(bytes(info_header(3, -2, 8, BI_RLE8)) + pixels));
    EXPECT_FALSE(image_from_dib(bytes(info_header(100000, -100000, 32))));
    BITMAPINFOHEADER huge_palette = info_header(1, 1, 8);
    huge_palette.biClrUsed = 0x7FFFFFFF;
    EXPECT_FALSE(image_from_dib(bytes(huge_palette) + pixels));
}

TEST(ClipboardImage, WritesABottomUpDibV5WithAlpha) {
    const std::string dib = dibv5_from_image(translucent);
    ASSERT_EQ(dib.size(), sizeof(BITMAPV5HEADER) + translucent.pixels.size());
    BITMAPV5HEADER header;
    std::memcpy(&header, dib.data(), sizeof(header));
    EXPECT_EQ(header.bV5Height, 2);  // positive: some programs cannot read top-down DIBs
    EXPECT_EQ(header.bV5AlphaMask, 0xFF000000u);
    EXPECT_EQ(dib.substr(sizeof(header)), rows_of(translucent, true));
    EXPECT_EQ(image_from_dib(dib), translucent);
}

TEST(ClipboardImage, PngKeepsAlphaAndDropsItWhenOpaque) {
    const std::optional<std::string> with_alpha = png_from_image(translucent);
    ASSERT_TRUE(with_alpha);
    EXPECT_TRUE(is_png(*with_alpha));
    EXPECT_EQ(png_colour_type(*with_alpha), 6);  // RGBA
    EXPECT_EQ(image_from_png(*with_alpha), translucent);

    const std::optional<std::string> without_alpha = png_from_image(opaque_colours);
    ASSERT_TRUE(without_alpha);
    EXPECT_EQ(png_colour_type(*without_alpha), 2);  // RGB
    EXPECT_EQ(image_from_png(*without_alpha), opaque_colours);
}

TEST(ClipboardImage, ConvertsBetweenDibAndPng) {
    const std::string dib = bytes(v5_header(3, 2)) + rows_of(translucent, true);
    const std::optional<std::string> png = png_from_dib(dib);
    ASSERT_TRUE(png);
    const std::optional<std::string> back = dibv5_from_png(*png);
    ASSERT_TRUE(back);
    EXPECT_EQ(image_from_dib(*back), translucent);
}

TEST(ClipboardImage, RejectsBrokenPngs) {
    const std::optional<std::string> png = png_from_image(opaque_colours);
    ASSERT_TRUE(png);
    EXPECT_FALSE(image_from_png("not a png"));
    EXPECT_FALSE(image_from_png(png->substr(0, 30)));
    EXPECT_FALSE(dibv5_from_png(png->substr(0, png->size() / 2)));
    EXPECT_FALSE(png_from_image(BgraImage{2, 2, {1, 2, 3}}));
    EXPECT_FALSE(png_from_dib("nonsense"));
}
