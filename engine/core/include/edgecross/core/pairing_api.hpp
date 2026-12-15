#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/core/paired_devices.hpp"

namespace edgecross::core {

// What the pairing methods of the local API do (docs/ipc.md). The engine
// reports how pairing goes in "engine.status".
struct PairingApi {
    std::function<void()> show_code;
    std::function<void(const ConnectTo& address, std::uint32_t code)> enter_code;
    std::function<void()> cancel;
    std::function<std::vector<PairedDevice>()> devices;
    // Returns false if no paired device has this id.
    std::function<bool(const std::string& id)> remove_device;
};

// Registers "pairing.showCode", "pairing.enterCode", "pairing.cancel",
// "devices.list" and "devices.remove". Invalid parameters get -32602 with a
// sentence for the user.
void register_pairing_methods(JsonRpcDispatcher& dispatcher, PairingApi api);

// How a paired device looks in "devices.list".
[[nodiscard]] nlohmann::json to_json(const PairedDevice& device);

}  // namespace edgecross::core
