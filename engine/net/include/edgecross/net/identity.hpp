#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace edgecross::net {

// This device's key and self-signed certificate, which other devices pin when
// they pair with it.
struct Identity {
    std::filesystem::path certificate;           // PEM
    std::filesystem::path private_key;           // PEM; only the user can read it
    std::vector<std::uint8_t> certificate_der;   // what the other devices pin
};

// Reads the identity in `folder` (device.crt and device.key), and makes a new
// one the first time: an EC P-256 key and a certificate valid for 100 years.
// Names and dates do not matter, because devices compare whole certificates.
// Throws std::runtime_error with a message for the user.
[[nodiscard]] Identity load_or_create_identity(const std::filesystem::path& folder);

}  // namespace edgecross::net
