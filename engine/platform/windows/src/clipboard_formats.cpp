#include "clipboard_formats.hpp"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <limits>

#include "wide_text.hpp"

namespace edgecross::platform {

namespace {

using Microsoft::WRL::ComPtr;

// 8192 x 8192: far more than any screen, and bigger images would not fit in
// the 10 MB of the shared clipboard as a PNG anyway.
constexpr std::uint64_t max_pixels = std::uint64_t{1} << 26;

// Missing from the SDK's headers.
constexpr DWORD bi_alphabitfields = 6;

template <class T>
T load(std::string_view data, std::size_t offset) {
    T value;
    std::memcpy(&value, data.data() + offset, sizeof(T));
    return value;
}

// One colour of a 16- or 32-bit pixel, scaled to 8 bits.
class Channel {
public:
    explicit Channel(std::uint32_t mask) : mask_(mask) {
        if (mask != 0) {
            shift_ = std::countr_zero(mask);
            max_ = mask >> shift_;
        }
    }

    [[nodiscard]] bool present() const { return max_ != 0; }

    [[nodiscard]] std::uint8_t operator()(std::uint32_t pixel) const {
        if (max_ == 0) return 0;
        const std::uint64_t value = (pixel & mask_) >> shift_;
        return static_cast<std::uint8_t>(value * 255 / max_);
    }

private:
    std::uint32_t mask_ = 0;
    int shift_ = 0;
    std::uint32_t max_ = 0;
};

// WIC needs COM on the calling thread, which may or may not have it already.
class ComScope {
public:
    ComScope() : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(result_)) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    HRESULT result_;
};

ComPtr<IWICImagingFactory> imaging_factory() {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        return nullptr;
    }
    return factory;
}

bool opaque(const BgraImage& image) {
    for (std::size_t i = 3; i < image.pixels.size(); i += 4) {
        if (image.pixels[i] != 255) return false;
    }
    return true;
}

std::optional<std::string> encode_png(const BgraImage& image) {
    const ComScope com;
    const ComPtr<IWICImagingFactory> factory = imaging_factory();
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    if (factory == nullptr || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, &options)) || FAILED(frame->Initialize(options.Get())) ||
        FAILED(frame->SetSize(static_cast<UINT>(image.width), static_cast<UINT>(image.height)))) {
        return std::nullopt;
    }

    const bool without_alpha = opaque(image);
    const WICPixelFormatGUID wanted = without_alpha ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    WICPixelFormatGUID format = wanted;
    if (FAILED(frame->SetPixelFormat(&format)) || format != wanted) return std::nullopt;

    std::vector<BYTE> pixels;
    UINT stride = static_cast<UINT>(image.width) * 4;
    if (without_alpha) {
        stride = static_cast<UINT>(image.width) * 3;
        pixels.reserve(image.pixels.size() / 4 * 3);
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            pixels.insert(pixels.end(), image.pixels.begin() + static_cast<std::ptrdiff_t>(i),
                          image.pixels.begin() + static_cast<std::ptrdiff_t>(i + 3));
        }
    } else {
        pixels.assign(image.pixels.begin(), image.pixels.end());
    }
    if (FAILED(frame->WritePixels(static_cast<UINT>(image.height), stride, static_cast<UINT>(pixels.size()),
                                  pixels.data())) ||
        FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
        return std::nullopt;
    }

    HGLOBAL memory = nullptr;
    STATSTG status{};
    if (FAILED(GetHGlobalFromStream(stream.Get(), &memory)) || FAILED(stream->Stat(&status, STATFLAG_NONAME))) {
        return std::nullopt;
    }
    const auto size = static_cast<std::size_t>(status.cbSize.QuadPart);
    const void* bytes = GlobalLock(memory);
    if (bytes == nullptr) return std::nullopt;
    std::string png(static_cast<const char*>(bytes), size);
    GlobalUnlock(memory);
    return png;
}

}  // namespace

std::string text_from_clipboard(std::wstring_view text) {
    text = text.substr(0, text.find(L'\0'));
    std::wstring lines;
    lines.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') continue;
        lines += text[i];
    }
    return to_utf8(lines);
}

std::wstring clipboard_text(std::string_view text) {
    const std::wstring wide = to_wide(text);
    std::wstring lines;
    lines.reserve(wide.size() + wide.size() / 16);
    for (std::size_t i = 0; i < wide.size(); ++i) {
        if (wide[i] == L'\n' && (i == 0 || wide[i - 1] != L'\r')) lines += L'\r';
        lines += wide[i];
    }
    return lines;
}

bool is_sensitive(bool exclude_from_monitoring, std::optional<std::string_view> history_permission) {
    if (exclude_from_monitoring) return true;
    if (!history_permission) return false;
    if (history_permission->size() < sizeof(DWORD)) return true;  // unreadable, so better not share it
    return load<DWORD>(*history_permission, 0) == 0;
}

bool is_png(std::string_view data) {
    constexpr std::string_view signature("\x89PNG\r\n\x1A\n", 8);
    return data.starts_with(signature);
}

std::optional<BgraImage> image_from_dib(std::string_view dib) {
    if (dib.size() < sizeof(BITMAPINFOHEADER)) return std::nullopt;
    const auto header = load<BITMAPINFOHEADER>(dib, 0);
    if (header.biSize < sizeof(BITMAPINFOHEADER) || header.biSize > dib.size()) return std::nullopt;
    const int bits = header.biBitCount;
    const std::int64_t width = header.biWidth;
    const std::int64_t height = header.biHeight;
    const std::uint64_t rows = height < 0 ? static_cast<std::uint64_t>(-height) : static_cast<std::uint64_t>(height);
    if (width <= 0 || rows == 0 || static_cast<std::uint64_t>(width) * rows > max_pixels) return std::nullopt;

    std::size_t offset = header.biSize;
    std::array<std::uint32_t, 4> masks{};  // red, green, blue, alpha
    switch (header.biCompression) {
        case BI_RGB:
            if (bits == 16) {
                masks = {0x7C00, 0x03E0, 0x001F, 0};
            } else if (bits == 24 || bits == 32) {
                // The fourth byte of a 32-bit pixel is officially unused, but holds alpha in practice.
                masks = {0x00FF0000, 0x0000FF00, 0x000000FF, bits == 32 ? 0xFF000000 : 0};
            } else if (bits != 1 && bits != 4 && bits != 8) {
                return std::nullopt;
            }
            break;
        case BI_BITFIELDS:
        case bi_alphabitfields: {
            if (bits != 16 && bits != 32) return std::nullopt;
            const std::size_t count = header.biCompression == bi_alphabitfields ? 4 : 3;
            if (header.biSize > sizeof(BITMAPINFOHEADER)) {  // newer headers hold the masks themselves
                constexpr std::size_t masks_at = sizeof(BITMAPINFOHEADER);
                for (std::size_t i = 0; i < 4 && masks_at + 4 * (i + 1) <= header.biSize; ++i) {
                    masks[i] = load<std::uint32_t>(dib, masks_at + 4 * i);
                }
            } else {
                if (dib.size() < offset + 4 * count) return std::nullopt;
                for (std::size_t i = 0; i < count; ++i) masks[i] = load<std::uint32_t>(dib, offset + 4 * i);
                offset += 4 * count;
            }
            break;
        }
        default: return std::nullopt;  // run-length encoded, JPEG or PNG: no clipboard uses them
    }

    std::uint64_t colours = header.biClrUsed;
    if (colours == 0 && bits <= 8) colours = std::uint64_t{1} << bits;
    if (colours > (dib.size() - offset) / 4) return std::nullopt;
    const std::size_t palette = offset;
    offset += static_cast<std::size_t>(colours) * 4;

    const std::uint64_t stride = (static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(bits) + 31) / 32 * 4;
    const std::uint64_t image_bytes = stride * rows;
    // Some programs repeat the masks after a newer header.
    if (header.biCompression == BI_BITFIELDS && header.biSize > sizeof(BITMAPINFOHEADER) &&
        dib.size() == offset + 3 * sizeof(std::uint32_t) + image_bytes) {
        offset += 3 * sizeof(std::uint32_t);
    }
    if (dib.size() - offset < image_bytes) return std::nullopt;

    BgraImage image;
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(rows);
    image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(rows) * 4);
    const Channel red(masks[0]);
    const Channel green(masks[1]);
    const Channel blue(masks[2]);
    const Channel alpha(masks[3]);
    const auto* base = reinterpret_cast<const std::uint8_t*>(dib.data() + offset);

    for (std::uint64_t y = 0; y < rows; ++y) {
        const std::uint8_t* row = base + (height > 0 ? rows - 1 - y : y) * stride;
        std::uint8_t* out = image.pixels.data() + y * static_cast<std::uint64_t>(width) * 4;
        for (std::int64_t x = 0; x < width; ++x, out += 4) {
            if (bits <= 8) {
                const std::uint64_t bit = static_cast<std::uint64_t>(x) * static_cast<std::uint64_t>(bits);
                const unsigned index =
                    (row[bit / 8] >> (8 - bits - static_cast<int>(bit % 8))) & ((1u << bits) - 1);
                if (index < colours) {
                    const auto colour = load<RGBQUAD>(dib, palette + 4 * std::size_t{index});
                    out[0] = colour.rgbBlue;
                    out[1] = colour.rgbGreen;
                    out[2] = colour.rgbRed;
                } else {
                    out[0] = out[1] = out[2] = 0;
                }
                out[3] = 255;
            } else if (bits == 24) {
                std::memcpy(out, row + x * 3, 3);
                out[3] = 255;
            } else {
                std::uint32_t pixel = 0;
                std::memcpy(&pixel, row + x * (bits / 8), static_cast<std::size_t>(bits / 8));
                out[0] = blue(pixel);
                out[1] = green(pixel);
                out[2] = red(pixel);
                out[3] = alpha.present() ? alpha(pixel) : 255;
            }
        }
    }

    if (alpha.present()) {
        bool unused = true;
        for (std::size_t i = 3; i < image.pixels.size() && unused; i += 4) unused = image.pixels[i] == 0;
        if (unused) {
            for (std::size_t i = 3; i < image.pixels.size(); i += 4) image.pixels[i] = 255;
        }
    }
    return image;
}

std::string dibv5_from_image(const BgraImage& image) {
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = image.width;
    header.bV5Height = image.height;  // positive: rows from the bottom
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5SizeImage = static_cast<DWORD>(image.pixels.size());
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;
    header.bV5CSType = LCS_sRGB;
    header.bV5Intent = LCS_GM_IMAGES;

    std::string dib(sizeof(header) + image.pixels.size(), '\0');
    std::memcpy(dib.data(), &header, sizeof(header));
    const std::size_t row_bytes = static_cast<std::size_t>(image.width) * 4;
    for (int y = 0; y < image.height; ++y) {
        std::memcpy(dib.data() + sizeof(header) + static_cast<std::size_t>(image.height - 1 - y) * row_bytes,
                    image.pixels.data() + static_cast<std::size_t>(y) * row_bytes, row_bytes);
    }
    return dib;
}

std::optional<std::string> png_from_image(const BgraImage& image) {
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() != static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4) {
        return std::nullopt;
    }
    return encode_png(image);
}

std::optional<BgraImage> image_from_png(std::string_view png) {
    if (!is_png(png) || png.size() > std::numeric_limits<DWORD>::max()) return std::nullopt;
    const ComScope com;
    const ComPtr<IWICImagingFactory> factory = imaging_factory();
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> converted;
    UINT width = 0;
    UINT height = 0;
    // WIC only reads from the memory it is given.
    auto* bytes = reinterpret_cast<BYTE*>(const_cast<char*>(png.data()));
    if (factory == nullptr || FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(bytes, static_cast<DWORD>(png.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || width == 0 ||
        height == 0 || std::uint64_t{width} * height > max_pixels ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.Get(), &converted))) {
        return std::nullopt;
    }
    BgraImage image;
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    image.pixels.resize(std::size_t{width} * height * 4);
    if (FAILED(converted->CopyPixels(nullptr, width * 4, static_cast<UINT>(image.pixels.size()),
                                     image.pixels.data()))) {
        return std::nullopt;
    }
    return image;
}

std::optional<std::string> png_from_dib(std::string_view dib) {
    const std::optional<BgraImage> image = image_from_dib(dib);
    if (!image) return std::nullopt;
    return png_from_image(*image);
}

std::optional<std::string> dibv5_from_png(std::string_view png) {
    const std::optional<BgraImage> image = image_from_png(png);
    if (!image) return std::nullopt;
    return dibv5_from_image(*image);
}

}  // namespace edgecross::platform
