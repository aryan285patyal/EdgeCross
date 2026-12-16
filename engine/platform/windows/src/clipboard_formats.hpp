#pragma once

// Conversions between the formats of the Windows clipboard and the shared ones
// (core::text_mime_type, core::png_mime_type). They never touch the clipboard
// itself, so they can be tested without destroying what the user copied.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::platform {

// CF_UNICODETEXT to shared text: UTF-8 with "\n" line ends, ending at the
// first zero. Other systems would show the "\r" of "\r\n".
[[nodiscard]] std::string text_from_clipboard(std::wstring_view text);

// Shared text to CF_UNICODETEXT (without the final zero): "\n" becomes "\r\n",
// which older Windows programs need to start a new line.
[[nodiscard]] std::wstring clipboard_text(std::string_view text);

// Whether a password manager asked programs that watch the clipboard to leave
// the content alone: it set ExcludeClipboardContentFromMonitorProcessing, or
// CanIncludeInClipboardHistory with the DWORD 0. `history_permission` is the
// data of the latter, if the clipboard has it.
[[nodiscard]] bool is_sensitive(bool exclude_from_monitoring, std::optional<std::string_view> history_permission);

// An image as rows of blue, green, red and alpha bytes from the top, the alpha
// not premultiplied.
struct BgraImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;  // width * height * 4

    friend bool operator==(const BgraImage&, const BgraImage&) = default;
};

// Whether `data` starts like a PNG file.
[[nodiscard]] bool is_png(std::string_view data);

// The contents of a CF_DIB or CF_DIBV5 (a header, perhaps masks and colours,
// then the pixels). Uncompressed 1, 4, 8, 16, 24 and 32 bits per pixel; empty
// for anything else or damaged data. A 32-bit image whose alpha is 0
// everywhere is taken as opaque: many programs leave that byte unused.
[[nodiscard]] std::optional<BgraImage> image_from_dib(std::string_view dib);

// A CF_DIBV5 of `image`: 32 bits with alpha, rows from the bottom, because some
// programs cannot read top-down DIBs.
[[nodiscard]] std::string dibv5_from_image(const BgraImage& image);

// PNG through WIC. Opaque images are saved without alpha, which makes them smaller.
[[nodiscard]] std::optional<std::string> png_from_image(const BgraImage& image);
[[nodiscard]] std::optional<BgraImage> image_from_png(std::string_view png);

[[nodiscard]] std::optional<std::string> png_from_dib(std::string_view dib);
[[nodiscard]] std::optional<std::string> dibv5_from_png(std::string_view png);

}  // namespace edgecross::platform
