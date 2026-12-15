#include "edgecross/core/pairing_api.hpp"

#include <stdexcept>
#include <utility>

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
    dispatcher.register_method("devices.list", [devices = api.devices](const json&) {
        json list = json::array();
        for (const PairedDevice& device : devices()) list.push_back(to_json(device));
        return json{{"devices", std::move(list)}};
    });
    dispatcher.register_method("devices.remove", [remove = api.remove_device](const json& params) {
        if (!remove(text_param(params, "id"))) {
            throw JsonRpcError(rpc_error::invalid_params, "No paired device has this id.");
        }
        return json::object();
    });
}

}  // namespace edgecross::core
