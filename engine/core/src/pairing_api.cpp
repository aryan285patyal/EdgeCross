#include "edgecross/core/pairing_api.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "edgecross/core/link_session.hpp"
#include "edgecross/core/pairing.hpp"

namespace edgecross::core {

namespace {

using nlohmann::json;

std::string text_param(const json& params, const char* name) {
    const auto field = params.is_object() ? params.find(name) : params.end();
    if (field == params.end() || !field->is_string()) {
        throw JsonRpcError(rpc_error::invalid_params, "\"" + std::string(name) + "\" must be a text");
    }
    return field->get<std::string>();
}

}  // namespace

json to_json(const PairedDevice& device) {
    json result{{"id", device_id(device.certificate)}, {"name", device.name}};
    if (device.address) result["address"] = format_device_address(*device.address);
    return result;
}

json to_json(const NearbyDevice& nearby, bool paired) {
    const Announcement& device = nearby.device;
    json result{{"id", device.id},
                {"name", device.name},
                {"ip", nearby.address},
                {"paired", paired},
                {"appVersion", device.app_version},
                // Pairing works with any version; sharing needs the same protocol.
                {"compatible", device.protocol_version == link_protocol_version}};
    if (device.port != 0) result["address"] = format_device_address({nearby.address, device.port});
    return result;
}

void register_pairing_methods(JsonRpcDispatcher& dispatcher, PairingApi api) {
    dispatcher.register_method("pairing.showCode", [show = api.show_code](const json&) {
        show();
        return json::object();
    });
    dispatcher.register_method("pairing.enterCode", [enter = api.enter_code](const json& params) {
        const auto code = parse_pairing_code(text_param(params, "code"));
        if (!code) throw JsonRpcError(rpc_error::invalid_params, "The code has 6 digits.");
        const std::string address_text = text_param(params, "address");
        ConnectTo address;
        try {
            address = parse_device_address(address_text);
        } catch (const std::invalid_argument& error) {
            std::string message = error.what();
            message[0] = static_cast<char>(message[0] - 'a' + 'A');
            throw JsonRpcError(rpc_error::invalid_params, message + ".");
        }
        enter(address, *code);
        return json::object();
    });
    dispatcher.register_method("pairing.cancel", [cancel = api.cancel](const json&) {
        cancel();
        return json::object();
    });
    dispatcher.register_method("devices.list", [devices = api.devices, connected = api.connected_device,
                                                round_trip = api.round_trip](const json&) {
        const std::optional<std::string> connected_id = connected();
        json list = json::array();
        for (const PairedDevice& device : devices()) {
            json entry = to_json(device);
            const bool is_connected = connected_id && *connected_id == entry["id"].get<std::string>();
            entry["connected"] = is_connected;
            entry["latencyMs"] = nullptr;
            if (is_connected) {
                if (const auto time = round_trip()) {
                    entry["latencyMs"] = std::round(static_cast<double>(time->count()) / 100.0) / 10.0;
                }
            }
            list.push_back(std::move(entry));
        }
        return json{{"devices", std::move(list)}};
    });
    dispatcher.register_method("devices.nearby", [devices = api.devices, nearby = api.nearby](const json&) {
        const NearbyList heard = nearby();
        std::vector<std::string> paired_ids;
        for (const PairedDevice& device : devices()) paired_ids.push_back(device_id(device.certificate));
        json list = json::array();
        for (const NearbyDevice& device : heard.devices) {
            const bool paired = std::find(paired_ids.begin(), paired_ids.end(), device.device.id) != paired_ids.end();
            list.push_back(to_json(device, paired));
        }
        return json{{"devices", std::move(list)},
                    {"error", heard.error.empty() ? json(nullptr) : json(heard.error)}};
    });
    dispatcher.register_method("devices.remove", [remove = api.remove_device](const json& params) {
        if (!remove(text_param(params, "id"))) {
            throw JsonRpcError(rpc_error::invalid_params, "No paired device has this id.");
        }
        return json::object();
    });
}

}  // namespace edgecross::core
