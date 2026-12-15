#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "edgecross/core/json_rpc.hpp"

// The Settings screen's switching and input options (issue #14,
// docs/settings.md). They live in link.json, next to anything else the user
// wrote there.
namespace edgecross::core {

struct SettingsView {
    nlohmann::json file = nlohmann::json::object();  // link.json as it is
    std::string this_device;
    std::vector<std::string> other_devices;  // the paired ones
    std::optional<bool> autostart;           // empty if it cannot be read
    // Whether this device has the keyboard and mouse, so that the switching
    // options apply here.
    bool controls = false;
    // Why link.json cannot be read, if it cannot.
    std::string problem;
};

struct SettingsApi {
    std::function<SettingsView()> view;
    // Writes the new link.json and applies it. Throws std::runtime_error.
    std::function<void(const nlohmann::json& file)> save;
    // Throws std::runtime_error.
    std::function<void(bool on)> set_autostart;
};

// Changes link.json as "settings.set" asks; throws JsonRpcError with a
// sentence for the user if a value is not allowed.
[[nodiscard]] nlohmann::json apply_settings(const nlohmann::json& file, const nlohmann::json& params,
                                            const std::string& this_device);

// Registers "settings.get" and "settings.set" (docs/ipc.md).
void register_settings_methods(JsonRpcDispatcher& dispatcher, SettingsApi api);

}  // namespace edgecross::core
