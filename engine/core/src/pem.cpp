#include "edgecross/core/pem.hpp"

#include <algorithm>
#include <stdexcept>

namespace edgecross::core {

namespace {

constexpr std::string_view begin_marker = "-----BEGIN CERTIFICATE-----";
constexpr std::string_view end_marker = "-----END CERTIFICATE-----";
constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

}  // namespace

std::vector<std::uint8_t> decode_base64(std::string_view text) {
    std::vector<std::uint8_t> bytes;
    std::uint32_t bits = 0;
    int characters = 0;  // in the current group of four
    int padding = 0;
    for (char c : text) {
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t') continue;
        const auto value = alphabet.find(c);
        if (c == '=') {
            ++padding;
        } else if (value == std::string_view::npos || padding > 0) {
            throw std::invalid_argument("the certificate is not valid base64");
        }
        bits = bits << 6 | (c == '=' ? 0 : static_cast<std::uint32_t>(value));
        if (++characters == 4) {
            if (padding > 2) break;
            for (int i = 0; i < 3 - padding; ++i) {
                bytes.push_back(static_cast<std::uint8_t>(bits >> (16 - 8 * i) & 0xFF));
            }
            bits = 0;
            characters = 0;
        }
    }
    if (characters != 0) throw std::invalid_argument("the certificate is cut off");
    return bytes;
}

std::string encode_base64(std::span<const std::uint8_t> bytes) {
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t count = std::min<std::size_t>(3, bytes.size() - i);
        std::uint32_t bits = 0;
        for (std::size_t j = 0; j < 3; ++j) bits = bits << 8 | (j < count ? bytes[i + j] : 0u);
        for (std::size_t j = 0; j < 4; ++j) text += j <= count ? alphabet[bits >> (18 - 6 * j) & 0x3F] : '=';
    }
    return text;
}

std::vector<std::uint8_t> certificate_from_pem(std::string_view pem) {
    const auto begin = pem.find(begin_marker);
    if (begin == std::string_view::npos) throw std::invalid_argument("there is no certificate in it");
    const auto body = begin + begin_marker.size();
    const auto end = pem.find(end_marker, body);
    if (end == std::string_view::npos) throw std::invalid_argument("the certificate is cut off");
    auto bytes = decode_base64(pem.substr(body, end - body));
    if (bytes.empty()) throw std::invalid_argument("the certificate is empty");
    return bytes;
}

}  // namespace edgecross::core
