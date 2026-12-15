#include "edgecross/core/shared_layout.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <nlohmann/json.hpp>

namespace edgecross::core {

namespace {

using nlohmann::json;

const json& field(const json& object, const char* name, const char* where) {
    const auto found = object.find(name);
    if (found == object.end()) throw std::invalid_argument(std::string(where) + " needs \"" + name + "\"");
    return *found;
}

std::string text(const json& object, const char* name, const char* where) {
    const json& value = field(object, name, where);
    if (!value.is_string()) throw std::invalid_argument("\"" + std::string(name) + "\" must be a text");
    return value.get<std::string>();
}

double number(const json& object, const char* name, const char* where) {
    const json& value = field(object, name, where);
    if (!value.is_number() || !std::isfinite(value.get<double>())) {
        throw std::invalid_argument("\"" + std::string(name) + "\" must be a number");
    }
    return value.get<double>();
}

json monitor_json(const Monitor& monitor) {
    return {{"name", monitor.name},
            {"x", monitor.origin.x},
            {"y", monitor.origin.y},
            {"width", monitor.pixels.width},
            {"height", monitor.pixels.height},
            {"width_mm", monitor.millimetres.width},
            {"height_mm", monitor.millimetres.height}};
}

Monitor parse_monitor(const json& value) {
    if (!value.is_object()) throw std::invalid_argument("every known monitor must be a JSON object");
    const char* where = "a known monitor";
    return {text(value, "name", where),
            {number(value, "x", where), number(value, "y", where)},
            {number(value, "width", where), number(value, "height", where)},
            {number(value, "width_mm", where), number(value, "height_mm", where)}};
}

}  // namespace

bool operator==(const LayoutConfig::Placement& a, const LayoutConfig::Placement& b) {
    return a.device == b.device && a.monitor == b.monitor && a.at == b.at;
}

bool operator==(const SharedLayout& a, const SharedLayout& b) {
    return a.config.placements == b.config.placements && a.edited_at_ms == b.edited_at_ms &&
           a.edited_by == b.edited_by;
}

bool replaces(const SharedLayout& candidate, const SharedLayout& current) {
    return std::tie(candidate.edited_at_ms, candidate.edited_by) > std::tie(current.edited_at_ms, current.edited_by);
}

v1::LayoutUpdate to_wire(const SharedLayout& layout) {
    v1::LayoutUpdate update;
    update.set_edited_at_ms(layout.edited_at_ms);
    update.set_edited_by(layout.edited_by);
    for (const LayoutConfig::Placement& place : layout.config.placements) {
        v1::LayoutPlacement& placement = *update.add_placements();
        placement.set_device(place.device);
        placement.set_monitor(place.monitor);
        placement.set_x_mm(place.at.x);
        placement.set_y_mm(place.at.y);
    }
    return update;
}

SharedLayout from_wire(const v1::LayoutUpdate& update) {
    SharedLayout layout;
    layout.edited_at_ms = update.edited_at_ms();
    layout.edited_by = update.edited_by();
    for (const v1::LayoutPlacement& placement : update.placements()) {
        if (!std::isfinite(placement.x_mm()) || !std::isfinite(placement.y_mm())) continue;
        layout.config.placements.push_back({placement.device(), placement.monitor(), {placement.x_mm(), placement.y_mm()}});
    }
    return layout;
}

LayoutFile parse_layout_file(std::string_view text_json) {
    json root;
    try {
        root = json::parse(text_json);
    } catch (const json::parse_error&) {
        throw std::invalid_argument("it is not valid JSON");
    }
    if (!root.is_object()) throw std::invalid_argument("it must hold a JSON object");
    LayoutFile file;
    if (const auto monitors = root.find("monitors"); monitors != root.end()) {
        if (!monitors->is_array()) throw std::invalid_argument("\"monitors\" must be a list");
        for (const json& place : *monitors) {
            if (!place.is_object()) throw std::invalid_argument("every monitor in \"monitors\" must be a JSON object");
            const char* where = "a monitor in \"monitors\"";
            file.layout.config.placements.push_back(
                {text(place, "device", where), text(place, "monitor", where), {number(place, "x", where), number(place, "y", where)}});
        }
    }
    if (const auto at = root.find("edited_at_ms"); at != root.end()) {
        if (!at->is_number_unsigned()) throw std::invalid_argument("\"edited_at_ms\" must be a whole number");
        file.layout.edited_at_ms = at->get<std::uint64_t>();
    }
    if (root.contains("edited_by")) file.layout.edited_by = text(root, "edited_by", "the file");
    if (const auto known = root.find("known_monitors"); known != root.end()) {
        if (!known->is_object()) throw std::invalid_argument("\"known_monitors\" must be a JSON object");
        for (const auto& [device, monitors] : known->items()) {
            if (!monitors.is_array()) throw std::invalid_argument("the known monitors of a device must be a list");
            std::vector<Monitor>& list = file.known[device];
            for (const json& monitor : monitors) list.push_back(parse_monitor(monitor));
        }
    }
    return file;
}

std::string layout_file_json(const LayoutFile& file) {
    json monitors = json::array();
    for (const LayoutConfig::Placement& place : file.layout.config.placements) {
        monitors.push_back({{"device", place.device}, {"monitor", place.monitor}, {"x", place.at.x}, {"y", place.at.y}});
    }
    json known = json::object();
    for (const auto& [device, list] : file.known) {
        json entries = json::array();
        for (const Monitor& monitor : list) entries.push_back(monitor_json(monitor));
        known[device] = std::move(entries);
    }
    const json root{{"monitors", std::move(monitors)},
                    {"edited_at_ms", file.layout.edited_at_ms},
                    {"edited_by", file.layout.edited_by},
                    {"known_monitors", std::move(known)}};
    return root.dump(2) + "\n";
}

std::optional<std::string> check_placements(const LayoutConfig& config, const KnownMonitors& monitors) {
    std::set<std::pair<std::string, std::string>> seen;
    std::vector<PlacedMonitor> placed;
    std::vector<std::string> names;  // of the device, for the order of `placed`
    std::map<std::string, DeviceIndex> devices;
    for (const LayoutConfig::Placement& place : config.placements) {
        if (!seen.insert({place.device, place.monitor}).second) {
            return place.monitor + " of " + place.device + " is placed twice.";
        }
        const auto device = monitors.find(place.device);
        if (device == monitors.end()) continue;
        const auto monitor = std::find_if(device->second.begin(), device->second.end(),
                                          [&](const Monitor& m) { return m.name == place.monitor; });
        if (monitor == device->second.end()) continue;
        const DeviceIndex index = devices.emplace(place.device, devices.size()).first->second;
        placed.push_back({index, *monitor, place.at});
    }
    try {
        const Layout layout(std::move(placed));
    } catch (const std::invalid_argument& error) {
        std::string message = error.what();  // "the monitors A and B overlap"
        message[0] = 'T';
        return message + ". Move one so that they only touch.";
    }
    return std::nullopt;
}

}  // namespace edgecross::core
