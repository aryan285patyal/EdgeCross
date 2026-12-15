#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edgecross/core/crypto.hpp"
#include "edgecross/core/link_config.hpp"

namespace edgecross::core {

// A device this one paired with: the only kind that may connect.
struct PairedDevice {
    std::string name;             // what it called itself when pairing
    Bytes certificate;            // DER, pinned
    std::optional<ConnectTo> address;  // where to reach it, if this device connects

    friend bool operator==(const PairedDevice&, const PairedDevice&) = default;
};

// A short, stable name for a paired device in the local API: the first 16
// hex digits of its certificate's SHA-256.
[[nodiscard]] std::string device_id(const Bytes& certificate);

// The list in paired.json, newest last. Throws std::invalid_argument with a
// message that names the problem.
[[nodiscard]] std::vector<PairedDevice> parse_paired_devices(std::string_view json);
[[nodiscard]] std::string paired_devices_json(const std::vector<PairedDevice>& devices);

// Adds a device, replacing any with the same certificate, and keeps it newest.
void add_paired_device(std::vector<PairedDevice>& devices, PairedDevice device);
// Removes the device with this id. Returns it, if there was one.
std::optional<PairedDevice> remove_paired_device(std::vector<PairedDevice>& devices, std::string_view id);

}  // namespace edgecross::core
