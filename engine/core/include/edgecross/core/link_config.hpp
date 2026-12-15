#pragma once

#include <cstdint>
#include <map>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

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

// "host", "host:port", "[ipv6]", "[ipv6]:port" or a bare IPv6 address; the
// port defaults to default_link_port. Throws std::invalid_argument.
[[nodiscard]] ConnectTo parse_device_address(std::string_view address);
// The other way round: "host:port", with brackets around an IPv6 address.
[[nodiscard]] std::string format_device_address(const ConnectTo& address);

// This device is controlled and waits for the other one to connect.
struct ListenOn {
    std::uint16_t port = default_link_port;
    friend bool operator==(const ListenOn&, const ListenOn&) = default;
};

// The link to the other device.
struct LinkConfig {
    std::variant<ConnectTo, ListenOn> role;
    std::string device_name;
    std::filesystem::path certificate;  // this device's certificate, PEM
    std::filesystem::path private_key;  // its key, PEM
    // The only certificates accepted from the other device (DER): those of the
    // paired devices.
    std::vector<std::vector<std::uint8_t>> peer_certificates;
    // A link file names the file with the one accepted certificate instead.
    std::filesystem::path peer_certificate;
    // Whether this device shares its clipboard and takes the other's (issue #37).
    bool share_clipboard = true;

    // Only on the device with the keyboard and mouse:
    std::optional<LayoutConfig> layout;
    SwitchOptions switching;
    // How fast the pointer moves on each other device, by its name (issue #14).
    std::map<std::string, double> speeds;
};

// The lock keys the settings offer, by the names link.json uses.
inline constexpr std::string_view lock_key_names[] = {"Scroll Lock", "Pause", "none"};
// Throws std::invalid_argument for another name.
[[nodiscard]] std::optional<HidUsage> parse_lock_key(std::string_view name);
[[nodiscard]] std::string_view lock_key_name(std::optional<HidUsage> key);

// The limits of the settings, so the Settings screen offers the same.
inline constexpr double max_dead_corner = 200;
inline constexpr double min_speed = 0.25;
inline constexpr double max_speed = 4;

// Reads the JSON text of a link file, which describes the link without
// pairing: for tests and development (docs/testing.md). Relative paths are relative to
// `directory`, the folder the file is in. Throws std::invalid_argument with a
// message that names the problem.
[[nodiscard]] LinkConfig parse_link_config(std::string_view json, const std::filesystem::path& directory);

// Reads the optional settings file of the background engine, which pairs
// instead (docs/pairing.md, docs/settings.md): "device_name", "listen",
// "layout", "hotkeys", "dead_corner", "lock_key", "speed" and "share_clipboard".
// Without "listen", the role is ListenOn the default port; the engine decides
// whether to listen. Throws std::invalid_argument like parse_link_config().
[[nodiscard]] LinkConfig parse_link_settings(std::string_view json, const std::string& default_device_name);

}  // namespace edgecross::core
