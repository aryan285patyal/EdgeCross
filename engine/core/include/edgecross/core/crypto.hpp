#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::core {

using Bytes = std::vector<std::uint8_t>;
using Sha256 = std::array<std::uint8_t, 32>;

// The few cryptographic building blocks pairing needs, from OpenSSL.
[[nodiscard]] Sha256 sha256(std::span<const std::uint8_t> data);
[[nodiscard]] Sha256 hmac_sha256(std::span<const std::uint8_t> key, std::span<const std::uint8_t> data);
// From the operating system's random source. Throws std::runtime_error if it fails.
[[nodiscard]] Bytes random_bytes(std::size_t count);
// Compares in a time that does not depend on where the first difference is.
[[nodiscard]] bool equal_in_constant_time(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b);

// Lowercase hexadecimal, two digits per byte.
[[nodiscard]] std::string to_hex(std::span<const std::uint8_t> bytes);

}  // namespace edgecross::core
