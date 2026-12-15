#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "edgecross/core/discovery.hpp"
#include "edgecross/core/json_rpc.hpp"
#include "edgecross/core/paired_devices.hpp"

namespace edgecross::core {

// The devices discovery heard (docs/discovery.md).
struct NearbyList {
    std::vector<NearbyDevice> devices;
    std::string error;  // why discovery does not work, for the user; empty if it does
};

// What the pairing methods of the local API do (docs/ipc.md). The engine
// reports how pairing goes in "engine.status".
struct PairingApi {
    std::function<void()> show_code;
    std::function<void(const ConnectTo& address, std::uint32_t code)> enter_code;
    std::function<void()> cancel;
    std::function<std::vector<PairedDevice>()> devices;
    // Returns false if no paired device has this id.
    std::function<bool(const std::string& id)> remove_device;
    // The id of the paired device the link is connected to, if any.
    std::function<std::optional<std::string>()> connected_device = [] { return std::optional<std::string>(); };
    // The round trip to it, if known.
    std::function<std::optional<std::chrono::microseconds>()> round_trip = [] {
        return std::optional<std::chrono::microseconds>();
    };
    // Starts discovery if it does not run yet.
    std::function<NearbyList()> nearby = [] { return NearbyList{{}, "This engine does not look for devices."}; };
};

// Registers "pairing.showCode", "pairing.enterCode", "pairing.cancel",
// "devices.list", "devices.remove" and "devices.nearby". Invalid parameters get -32602 with a
// sentence for the user.
void register_pairing_methods(JsonRpcDispatcher& dispatcher, PairingApi api);

// How a paired device looks in "devices.list".
[[nodiscard]] nlohmann::json to_json(const PairedDevice& device);
// How a device discovery heard looks in "devices.nearby". `paired` says
// whether it is one of the paired devices.
[[nodiscard]] nlohmann::json to_json(const NearbyDevice& device, bool paired);

}  // namespace edgecross::core
