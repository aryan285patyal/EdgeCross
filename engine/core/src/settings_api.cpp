#include "edgecross/core/settings_api.hpp"

#include <cctype>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "edgecross/core/link_config.hpp"

namespace edgecross::core {

namespace {

using nlohmann::json;

[[noreturn]] void refuse(const std::string& message) { throw JsonRpcError(rpc_error::invalid_params, message); }

// "the hotkey for Ubuntu is ..." becomes "The hotkey for Ubuntu is ....".
std::string sentence(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    if (!text.empty() && text.back() != '.') text += '.';
    return text;
}

json text_or_null(const json& object, const std::string& key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? *found : json(nullptr);
}

json view_json(const SettingsView& view) {
    // What link.json says, or the defaults if it cannot be used.
    LinkConfig config = parse_link_settings("{}", view.this_device);
    json problem = view.problem.empty() ? json(nullptr) : json(view.problem);
    try {
        config = parse_link_settings(view.file.dump(), view.this_device);
    } catch (const std::invalid_argument& error) {
        problem = "link.json cannot be used: " + std::string(error.what()) + ".";
    }
    const json hotkeys = view.file.contains("hotkeys") && view.file["hotkeys"].is_object() ? view.file["hotkeys"]
                                                                                           : json::object();
    json devices = json::array();
    devices.push_back({{"name", view.this_device}, {"here", true}, {"hotkey", text_or_null(hotkeys, view.this_device)},
                       {"speed", nullptr}});
    for (const std::string& name : view.other_devices) {
        const auto speed = config.speeds.find(name);
        devices.push_back({{"name", name},
                           {"here", false},
                           {"hotkey", text_or_null(hotkeys, name)},
                           {"speed", speed == config.speeds.end() ? 1.0 : speed->second}});
    }
    json lock_keys = json::array();
    for (const std::string_view name : lock_key_names) lock_keys.push_back(name);
    return {{"controls", view.controls},
            {"deadCorner", config.switching.dead_corner},
            {"lockKey", lock_key_name(config.switching.lock_key)},
            {"lockKeys", std::move(lock_keys)},
            {"devices", std::move(devices)},
            {"autostart", view.autostart ? json(*view.autostart) : json(nullptr)},
            {"shareClipboard", config.share_clipboard},
            {"limits", {{"deadCorner", max_dead_corner}, {"minSpeed", min_speed}, {"maxSpeed", max_speed}}},
            {"problem", std::move(problem)}};
}

double number(const json& value, const char* name) {
    if (!value.is_number() || !std::isfinite(value.get<double>())) refuse("\"" + std::string(name) + "\" must be a number");
    return value.get<double>();
}

}  // namespace

json apply_settings(const json& file, const json& params, const std::string& this_device) {
    if (!params.is_object()) refuse("the settings must be a JSON object");
    json changed = file.is_object() ? file : json::object();
    if (const auto corner = params.find("deadCorner"); corner != params.end()) {
        changed["dead_corner"] = number(*corner, "deadCorner");
    }
    if (const auto share = params.find("shareClipboard"); share != params.end()) {
        if (!share->is_boolean()) refuse("\"shareClipboard\" must be true or false");
        changed["share_clipboard"] = *share;
    }
    if (const auto key = params.find("lockKey"); key != params.end()) {
        if (!key->is_string()) refuse("\"lockKey\" must be a text");
        changed["lock_key"] = *key;
    }
    if (const auto hotkeys = params.find("hotkeys"); hotkeys != params.end()) {
        if (!hotkeys->is_object()) refuse("\"hotkeys\" must be a JSON object");
        json& stored = changed["hotkeys"];
        if (!stored.is_object()) stored = json::object();
        for (const auto& [device, hotkey] : hotkeys->items()) {
            if (hotkey.is_null() || (hotkey.is_string() && hotkey.get_ref<const std::string&>().empty())) {
                stored.erase(device);
            } else if (hotkey.is_string()) {
                stored[device] = hotkey;
            } else {
                refuse("the hotkey for " + device + " must be a text or null");
            }
        }
        if (stored.empty()) changed.erase("hotkeys");
    }
    if (const auto speeds = params.find("speeds"); speeds != params.end()) {
        if (!speeds->is_object()) refuse("\"speeds\" must be a JSON object");
        json& stored = changed["speed"];
        if (!stored.is_object()) stored = json::object();
        for (const auto& [device, speed] : speeds->items()) {
            if (number(speed, "speeds") == 1) {
                stored.erase(device);  // the default
            } else {
                stored[device] = speed;
            }
        }
        if (stored.empty()) changed.erase("speed");
    }
    try {
        (void)parse_link_settings(changed.dump(), this_device);
    } catch (const std::invalid_argument& error) {
        refuse(sentence(error.what()));
    }
    return changed;
}

void register_settings_methods(JsonRpcDispatcher& dispatcher, SettingsApi api) {
    dispatcher.register_method("settings.get", [view = api.view](const json&) { return view_json(view()); });
    dispatcher.register_method("settings.set", [api](const json& params) {
        const SettingsView view = api.view();
        const json changed = apply_settings(view.file, params, view.this_device);
        const auto autostart = params.is_object() ? params.find("autostart") : params.end();
        if (autostart != params.end() && !autostart->is_boolean()) refuse("\"autostart\" must be true or false");
        try {
            if (changed != view.file) api.save(changed);
            if (autostart != params.end() && autostart->get<bool>() != view.autostart) {
                api.set_autostart(autostart->get<bool>());
            }
        } catch (const std::runtime_error& error) {
            throw JsonRpcError(rpc_error::internal_error, error.what());
        }
        return json::object();
    });
}

}  // namespace edgecross::core
