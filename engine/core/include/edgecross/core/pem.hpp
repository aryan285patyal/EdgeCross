#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::core {

// The bytes (DER) of the first certificate in a PEM file's text. Pinning
// compares these with the certificate the peer presents. Throws
// std::invalid_argument if there is no readable certificate.
[[nodiscard]] std::vector<std::uint8_t> certificate_from_pem(std::string_view pem);

// Base64 as in PEM files. Decoding skips white space and throws
// std::invalid_argument for anything else that is not base64.
[[nodiscard]] std::vector<std::uint8_t> decode_base64(std::string_view text);
[[nodiscard]] std::string encode_base64(std::span<const std::uint8_t> bytes);

}  // namespace edgecross::core
