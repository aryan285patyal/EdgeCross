#pragma once

#include <filesystem>
#include <string>

#include "edgecross/core/link_config.hpp"

namespace edgecross::net::testing {

// A link file's contents for the device `self`, which expects `peer`. The
// names are those of the files in tests/certificates.
inline core::LinkConfig test_config(const std::string& self, const std::string& peer,
                                    std::variant<core::ConnectTo, core::ListenOn> role) {
    const std::filesystem::path folder = TEST_CERTIFICATES;
    core::LinkConfig config;
    config.role = std::move(role);
    config.device_name = self;
    config.certificate = folder / (self + ".crt");
    config.private_key = folder / (self + ".key");
    config.peer_certificate = folder / (peer + ".crt");
    return config;
}

}  // namespace edgecross::net::testing
