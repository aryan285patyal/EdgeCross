#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace edgecross::core {

// The bytes (DER) of the first certificate in a PEM file's text. Pinning
// compares these with the certificate the peer presents. Throws
// std::invalid_argument if there is no readable certificate.
[[nodiscard]] std::vector<std::uint8_t> certificate_from_pem(std::string_view pem);

}  // namespace edgecross::core
