// Uses the real clipboard, so it replaces what the user copied. It runs only
// when EDGECROSS_CLIPBOARD_TESTS=1, and puts the text that was there back
// afterwards; anything else that was copied, such as an image, is lost. With
// clipboard history on, the test's texts and images also show up there.
#include "edgecross/platform/windows_clipboard.hpp"

#include <windows.h>

#include "clipboard_formats.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace edgecross;
using namespace std::chrono_literals;

namespace {

core::ClipboardContent text_content(std::string text) {
    return {{{std::string(core::text_mime_type), std::move(text)}}};
}

std::string text_bytes(std::wstring_view text) {
    std::string data(reinterpret_cast<const char*>(text.data()), text.size() * sizeof(wchar_t));
    return data.append(sizeof(wchar_t), '\0');
}

std::string dword_bytes(DWORD value) { return std::string(reinterpret_cast<const char*>(&value), sizeof(value)); }

// A window of the test itself, standing in for another program.
class OtherProgram {
public:
    OtherProgram()
        : window_(CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr)) {}
    ~OtherProgram() { DestroyWindow(window_); }
    OtherProgram(const OtherProgram&) = delete;
    OtherProgram& operator=(const OtherProgram&) = delete;

    // Replaces the clipboard with these formats and their data; none empties it.
    bool copy(const std::vector<std::pair<UINT, std::string>>& formats) {
        if (!open()) return false;
        EmptyClipboard();
        bool all = true;
        for (const auto& [format, data] : formats) {
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, data.size());
            std::memcpy(GlobalLock(memory), data.data(), data.size());
            GlobalUnlock(memory);
            if (SetClipboardData(format, memory) == nullptr) {
                GlobalFree(memory);
                all = false;
            }
        }
        CloseClipboard();
        return all;
    }

    bool copy_text(std::wstring_view text) { return copy({{CF_UNICODETEXT, text_bytes(text)}}); }

    // Nothing if the clipboard does not have the format.
    std::optional<std::string> paste(UINT format) {
        if (!open()) return std::nullopt;
        std::optional<std::string> data;
        if (HANDLE handle = GetClipboardData(format)) {
            if (const void* bytes = GlobalLock(handle)) {
                data.emplace(static_cast<const char*>(bytes), GlobalSize(handle));
                GlobalUnlock(handle);
            }
        }
        CloseClipboard();
        return data;
    }

    std::optional<std::wstring> paste_text() {
        const std::optional<std::string> data = paste(CF_UNICODETEXT);
        if (!data) return std::nullopt;
        std::wstring text(reinterpret_cast<const wchar_t*>(data->data()), data->size() / sizeof(wchar_t));
        return text.substr(0, text.find(L'\0'));
    }

    // Keeps the clipboard open, as a slow or hung program would.
    bool open() {
        for (int i = 0; i < 100; ++i) {
            if (OpenClipboard(window_)) return true;
            Sleep(10);
        }
        return false;
    }

private:
    HWND window_;
};

class WindowsClipboardTest : public ::testing::Test {
protected:
    void SetUp() override {
        char enabled[8] = {};
        if (GetEnvironmentVariableA("EDGECROSS_CLIPBOARD_TESTS", enabled, sizeof(enabled)) == 0 ||
            std::string(enabled) != "1") {
            GTEST_SKIP() << "set EDGECROSS_CLIPBOARD_TESTS=1 to run tests that replace the clipboard";
        }
        enabled_ = true;
        saved_ = other_.paste_text();
    }

    void TearDown() override {
        if (!enabled_) return;
        if (saved_) {
            other_.copy_text(*saved_);
        } else {
            other_.copy({});
        }
    }

    OtherProgram other_;

private:
    bool enabled_ = false;
    std::optional<std::wstring> saved_;
};

// 3 x 2, the odd width giving padded DIB rows.
const platform::BgraImage translucent{3, 2, {10, 20, 30, 0,  40, 50, 60, 128,  70, 80, 90, 255,
                                             1,  2,  3,  64, 4,  5,  6,  200,  7,  8,  9,  255}};

std::string bottom_up_24_bit_dib() {
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = 3;
    header.biHeight = 2;
    header.biPlanes = 1;
    header.biBitCount = 24;
    std::string dib(reinterpret_cast<const char*>(&header), sizeof(header));
    const unsigned char rows[] = {255, 255, 255, 0, 0, 0, 128, 128, 128, 0, 0, 0,
                                  0,   0,   255, 0, 255, 0, 255, 0, 0, 0, 0, 0};
    return dib.append(reinterpret_cast<const char*>(rows), sizeof(rows));
}

const platform::BgraImage dib_image{3, 2, {0,   0,   255, 255,  0, 255, 0, 255,  255, 0,   0,   255,
                                           255, 255, 255, 255,  0, 0,   0, 255,  128, 128, 128, 255}};

}  // namespace

TEST_F(WindowsClipboardTest, WritesAndReadsText) {
    platform::WindowsClipboard clipboard;
    clipboard.write(text_content("first line\nsecond \xC3\xA9"));
    const core::ClipboardSnapshot snapshot = clipboard.read();
    EXPECT_FALSE(snapshot.sensitive);
    EXPECT_FALSE(snapshot.too_big);
    EXPECT_EQ(snapshot.content, text_content("first line\nsecond \xC3\xA9"));
    EXPECT_EQ(other_.paste_text(), L"first line\r\nsecond é");  // what Windows programs paste
}

TEST_F(WindowsClipboardTest, OwnWritesDoNotChangeTheCountButOtherProgramsDo) {
    platform::WindowsClipboard clipboard;
    ASSERT_TRUE(other_.copy_text(L"copied here"));
    const std::uint64_t before = clipboard.change_count();
    EXPECT_EQ(clipboard.change_count(), before);

    clipboard.write(text_content("from the other device"));
    EXPECT_EQ(clipboard.change_count(), before);
    clipboard.write(text_content("and again"));
    EXPECT_EQ(clipboard.change_count(), before);
    EXPECT_EQ(other_.paste_text(), L"and again");

    ASSERT_TRUE(other_.copy_text(L"copied here again"));
    const std::uint64_t after = clipboard.change_count();
    EXPECT_NE(after, before);
    EXPECT_EQ(clipboard.change_count(), after);
}

TEST_F(WindowsClipboardTest, WritesImagesThatEveryProgramCanPaste) {
    const std::optional<std::string> png = platform::png_from_image(translucent);
    ASSERT_TRUE(png);
    platform::WindowsClipboard clipboard;
    clipboard.write({{{std::string(core::png_mime_type), *png}}});

    EXPECT_EQ(clipboard.read().content, (core::ClipboardContent{{{std::string(core::png_mime_type), *png}}}));
    const std::optional<std::string> dibv5 = other_.paste(CF_DIBV5);
    ASSERT_TRUE(dibv5);
    EXPECT_EQ(platform::image_from_dib(*dibv5), translucent);
    const std::optional<std::string> dib = other_.paste(CF_DIB);  // made by Windows
    ASSERT_TRUE(dib);
    const std::optional<platform::BgraImage> image = platform::image_from_dib(*dib);
    ASSERT_TRUE(image);
    EXPECT_EQ(image->width, 3);
    EXPECT_EQ(image->height, 2);
}

TEST_F(WindowsClipboardTest, ReadsDibsAsPngAlongWithText) {
    ASSERT_TRUE(other_.copy({{CF_UNICODETEXT, text_bytes(L"a\r\nb")}, {CF_DIB, bottom_up_24_bit_dib()}}));
    platform::WindowsClipboard clipboard;
    const core::ClipboardSnapshot snapshot = clipboard.read();
    ASSERT_EQ(snapshot.content.items.size(), 2u);
    EXPECT_EQ(snapshot.content.items[0], (core::ClipboardItem{std::string(core::text_mime_type), "a\nb"}));
    EXPECT_EQ(snapshot.content.items[1].mime_type, core::png_mime_type);
    EXPECT_EQ(platform::image_from_png(snapshot.content.items[1].data), dib_image);
}

TEST_F(WindowsClipboardTest, LeavesOutWhatPasswordManagersMarked) {
    const UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    const UINT history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    platform::WindowsClipboard clipboard;

    ASSERT_TRUE(other_.copy({{CF_UNICODETEXT, text_bytes(L"secret")}, {exclude, dword_bytes(0)}}));
    EXPECT_EQ(clipboard.read(), (core::ClipboardSnapshot{{}, true, false}));

    ASSERT_TRUE(other_.copy({{CF_UNICODETEXT, text_bytes(L"secret")}, {history, dword_bytes(0)}}));
    EXPECT_EQ(clipboard.read(), (core::ClipboardSnapshot{{}, true, false}));

    ASSERT_TRUE(other_.copy({{CF_UNICODETEXT, text_bytes(L"public")}, {history, dword_bytes(1)}}));
    EXPECT_EQ(clipboard.read(), (core::ClipboardSnapshot{text_content("public"), false, false}));
}

TEST_F(WindowsClipboardTest, LeavesOutTooMuchText) {
    ASSERT_TRUE(other_.copy_text(std::wstring(core::max_clipboard_bytes + 1, L'a')));
    platform::WindowsClipboard clipboard;
    EXPECT_EQ(clipboard.read(), (core::ClipboardSnapshot{{}, false, true}));
}

TEST_F(WindowsClipboardTest, GivesUpQuicklyWhileAnotherProgramHoldsTheClipboard) {
    ASSERT_TRUE(other_.copy_text(L"kept"));
    platform::WindowsClipboard clipboard;
    ASSERT_TRUE(other_.open());
    const auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(clipboard.read(), core::ClipboardSnapshot{});
    clipboard.write(text_content("not written"));
    EXPECT_LT(std::chrono::steady_clock::now() - start, 2500ms);
    CloseClipboard();
    EXPECT_EQ(clipboard.read().content, text_content("kept"));
}

TEST_F(WindowsClipboardTest, WritingNothingSharedChangesNothing) {
    ASSERT_TRUE(other_.copy_text(L"kept"));
    platform::WindowsClipboard clipboard;
    const std::uint64_t before = clipboard.change_count();
    clipboard.write({});
    clipboard.write({{{"text/html", "<b>bold</b>"}}});
    EXPECT_EQ(clipboard.change_count(), before);
    EXPECT_EQ(other_.paste_text(), L"kept");
}
