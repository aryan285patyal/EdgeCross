#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "edgecross/core/layout.hpp"
#include "edgecross/core/remote_mode.hpp"

namespace edgecross::core {

inline constexpr std::uint16_t default_link_port = 24850;

// This device has the keyboard and mouse and connects to the other one.
struct ConnectTo {
    std::string host;
    std::uint16_t port = default_link_port;
    friend bool operator==(const ConnectTo&, const ConnectTo&) = default;
};

// This device is controlled and waits for the other one to connect.
struct ListenOn {
    std::uint16_t port = default_link_port;
    friend bool operator==(const ListenOn&, const ListenOn&) = default;
};

// The link to the one other device, read from a file until pairing (issue
// #10) and discovery (issue #11) replace it. docs/link.md shows the format.
struct LinkConfig {
    std::variant<ConnectTo, ListenOn> role;
    std::string device_name;
    std::filesystem::path certificate;       // this device's certificate, PEM
    std::filesystem::path private_key;       // its key, PEM
    std::filesystem::path peer_certificate;  // the only certificate accepted from the other device, PEM

    // Only on the device with the keyboard and mouse:
    std::optional<LayoutConfig> layout;
    SwitchOptions switching;
};

// Reads the JSON text of a link file. Relative paths are relative to
// `directory`, the folder the file is in. Throws std::invalid_argument with a
// message that names the problem.
[[nodiscard]] LinkConfig parse_link_config(std::string_view json, const std::filesystem::path& directory);

}  // namespace edgecross::core
