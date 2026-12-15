#include "edgecross/core/layout_api.hpp"

#include <cmath>
#include <utility>

namespace edgecross::core {

namespace {

using nlohmann::json;

json view_json(const LayoutView& view) {
    json devices = json::array();
    for (const LayoutDevice& device : view.devices) {
        json monitors = json::array();
        for (const Monitor& monitor : device.monitors) {
            monitors.push_back({{"name", monitor.name},
                                {"width", monitor.pixels.width},
                                {"height", monitor.pixels.height},
                                {"widthMm", monitor.millimetres.width},
                                {"heightMm", monitor.millimetres.height}});
        }
        devices.push_back({{"name", device.name},
                           {"here", device.here},
                           {"connected", device.connected},
                           {"monitors", std::move(monitors)}});
    }
    json placements = json::array();
    for (const LayoutConfig::Placement& place : view.layout.config.placements) {
        placements.push_back({{"device", place.device}, {"monitor", place.monitor}, {"x", place.at.x}, {"y", place.at.y}});
    }
    const SharedLayout& layout = view.layout;
    return {{"devices", std::move(devices)},
            {"placements", std::move(placements)},
            {"editedAt", layout.edited() ? json(layout.edited_at_ms) : json(nullptr)},
            {"editedBy", layout.edited() ? json(layout.edited_by) : json(nullptr)}};
}

[[noreturn]] void refuse(const std::string& message) { throw JsonRpcError(rpc_error::invalid_params, message); }

LayoutConfig parse_placements(const json& params) {
    const auto list = params.is_object() ? params.find("placements") : params.end();
    if (list == params.end() || !list->is_array()) refuse("\"placements\" must be a list");
    LayoutConfig config;
    for (const json& place : *list) {
        if (!place.is_object()) refuse("every placement must be a JSON object");
        const auto text = [&](const char* name) {
            const auto field = place.find(name);
            if (field == place.end() || !field->is_string()) refuse("\"" + std::string(name) + "\" must be a text");
            return field->get<std::string>();
        };
        const auto number = [&](const char* name) {
            const auto field = place.find(name);
            if (field == place.end() || !field->is_number() || !std::isfinite(field->get<double>())) {
                refuse("\"" + std::string(name) + "\" must be a number");
            }
            return field->get<double>();
        };
        config.placements.push_back({text("device"), text("monitor"), {number("x"), number("y")}});
    }
    return config;
}

}  // namespace

void register_layout_methods(JsonRpcDispatcher& dispatcher, LayoutApi api) {
    dispatcher.register_method("layout.get", [view = api.view](const json&) { return view_json(view()); });
    dispatcher.register_method("layout.set", [view = api.view, edit = api.edit](const json& params) {
        const LayoutConfig config = parse_placements(params);
        KnownMonitors monitors;
        for (const LayoutDevice& device : view().devices) monitors[device.name] = device.monitors;
        if (const auto problem = check_placements(config, monitors)) refuse(*problem);
        edit(config);
        return json::object();
    });
}

}  // namespace edgecross::core
