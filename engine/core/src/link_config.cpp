#include "edgecross/core/link_config.hpp"

#include <charconv>
#include <sstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace edgecross::core {

namespace {

using nlohmann::json;

std::string text_field(const json& config, const char* name) {
    const auto field = config.find(name);
    if (field == config.end() || !field->is_string() || field->get_ref<const std::string&>().empty()) {
        throw std::invalid_argument("\"" + std::string(name) + "\" is missing or not a text");
    }
    return field->get<std::string>();
}

std::filesystem::path path_field(const json& config, const char* name, const std::filesystem::path& directory) {
    const std::string text = text_field(config, name);
    // JSON is UTF-8; a plain string would be read in the local code page on Windows.
    return directory / std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::uint16_t checked_port(long long port) {
    if (port < 1 || port > 65535) throw std::invalid_argument("the port must be from 1 to 65535");
    return static_cast<std::uint16_t>(port);
}

std::uint16_t parse_port(std::string_view text) {
    int port = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), port);
    if (error != std::errc() || end != text.data() + text.size()) {
        throw std::invalid_argument("the port in the address is not a number");
    }
    return checked_port(port);
}

}  // namespace

ConnectTo parse_device_address(std::string_view address) {
    ConnectTo result;
    std::string_view rest;
    if (address.starts_with('[')) {
        const auto close = address.find(']');
        if (close == std::string_view::npos) throw std::invalid_argument("the address has a [ without a ]");
        result.host = address.substr(1, close - 1);
        rest = address.substr(close + 1);
    } else if (address.find(':') != address.rfind(':')) {
        result.host = address;
    } else {
        const auto colon = address.find(':');
        result.host = address.substr(0, colon);
        if (colon != std::string_view::npos) rest = address.substr(colon);
    }
    if (result.host.empty()) throw std::invalid_argument("the address has no host name or IP address");
    if (!rest.empty()) {
        if (rest.front() != ':') throw std::invalid_argument("the address must look like host:port");
        result.port = parse_port(rest.substr(1));
    }
    return result;
}

std::string format_device_address(const ConnectTo& address) {
    const bool ipv6 = address.host.find(':') != std::string::npos;
    return (ipv6 ? "[" + address.host + "]" : address.host) + ":" + std::to_string(address.port);
}

namespace {

std::variant<ConnectTo, ListenOn> parse_role(const json& config) {
    const bool connects = config.contains("connect");
    if (connects == config.contains("listen")) {
        throw std::invalid_argument("it needs either \"connect\" or \"listen\"");
    }
    if (connects) {
        try {
            return parse_device_address(text_field(config, "connect"));
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument(std::string("\"connect\": ") + error.what());
        }
    }
    const json& port = config.at("listen");
    if (!port.is_number_integer()) throw std::invalid_argument("\"listen\" must be a port number");
    return ListenOn{checked_port(port.get<long long>())};
}

double number_field(const json& object, const char* name, const std::string& where) {
    const auto field = object.find(name);
    if (field == object.end() || !field->is_number()) {
        throw std::invalid_argument("\"" + std::string(name) + "\" in " + where + " is missing or not a number");
    }
    return field->get<double>();
}

const json& object_field(const json& config, const char* name) {
    const json& field = config.at(name);
    if (!field.is_object()) throw std::invalid_argument("\"" + std::string(name) + "\" must be a JSON object");
    return field;
}

void parse_layout(const json& layout, LinkConfig& result) {
    const auto monitors = layout.find("monitors");
    if (monitors == layout.end() || !monitors->is_array() || monitors->empty()) {
        throw std::invalid_argument("\"layout\" needs a list of \"monitors\"");
    }
    result.layout.emplace();
    for (const json& monitor : *monitors) {
        if (!monitor.is_object()) throw std::invalid_argument("every monitor in \"layout\" must be a JSON object");
        result.layout->placements.push_back(
            {text_field(monitor, "device"), text_field(monitor, "monitor"),
             {number_field(monitor, "x", "\"layout\""), number_field(monitor, "y", "\"layout\"")}});
    }
    if (layout.contains("dead_corner")) {
        result.switching.dead_corner = number_field(layout, "dead_corner", "\"layout\"");
        if (result.switching.dead_corner < 0) throw std::invalid_argument("\"dead_corner\" must not be negative");
    }
}

std::string format_number(double value) {
    std::ostringstream text;
    text << value;
    return text.str();
}

// "dead_corner", "lock_key" and "speed" at the top, as the Settings screen writes them.
void parse_switching(const json& config, LinkConfig& result) {
    if (config.contains("dead_corner")) {
        const double corner = number_field(config, "dead_corner", "the file");
        if (corner < 0 || corner > max_dead_corner) {
            throw std::invalid_argument("\"dead_corner\" must be from 0 to " + format_number(max_dead_corner) +
                                        " pixels");
        }
        result.switching.dead_corner = corner;
    }
    if (config.contains("lock_key")) result.switching.lock_key = parse_lock_key(text_field(config, "lock_key"));
    if (config.contains("speed")) {
        for (const auto& [device, speed] : object_field(config, "speed").items()) {
            if (!speed.is_number() || speed.get<double>() < min_speed || speed.get<double>() > max_speed) {
                throw std::invalid_argument("the speed for " + device + " must be a number from " +
                                            format_number(min_speed) + " to " + format_number(max_speed));
            }
            result.speeds[device] = speed.get<double>();
        }
    }
}

// {"<device name>": "Ctrl+Alt+2", ...}
void parse_hotkeys(const json& hotkeys, LinkConfig& result) {
    SwitchOptions& switching = result.switching;
    for (const auto& [device, combination] : hotkeys.items()) {
        if (!combination.is_string()) throw std::invalid_argument("the hotkey for " + device + " is not a text");
        auto& hotkey = device == result.device_name ? switching.to_local : switching.to_remote;
        if (hotkey) throw std::invalid_argument("\"hotkeys\" names more than one other PC");
        hotkey = parse_hotkey(combination.get_ref<const std::string&>());
        // Extra modifiers do not stop a hotkey, so only the last key tells them apart.
        if (hotkey->key == switching.toggle.key) {
            throw std::invalid_argument("the hotkey for " + device + " ends with F12, which Ctrl+Alt+F12 already uses");
        }
    }
    if (switching.to_local && switching.to_remote && switching.to_local->key == switching.to_remote->key) {
        throw std::invalid_argument("both hotkeys end with the same key");
    }
}

}  // namespace

LinkConfig parse_link_config(std::string_view text, const std::filesystem::path& directory) {
    const json config = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (config.is_discarded()) throw std::invalid_argument("it is not valid JSON");
    if (!config.is_object()) throw std::invalid_argument("it must be a JSON object");
    LinkConfig result;
    result.role = parse_role(config);
    result.device_name = text_field(config, "device_name");
    result.certificate = path_field(config, "certificate", directory);
    result.private_key = path_field(config, "private_key", directory);
    result.peer_certificate = path_field(config, "peer_certificate", directory);
    for (const char* name : {"layout", "hotkeys"}) {
        if (config.contains(name) && std::holds_alternative<ListenOn>(result.role)) {
            throw std::invalid_argument("\"" + std::string(name) +
                                        "\" belongs in the link file of the PC with the keyboard and mouse");
        }
    }
    if (config.contains("layout")) parse_layout(object_field(config, "layout"), result);
    if (config.contains("hotkeys")) parse_hotkeys(object_field(config, "hotkeys"), result);
    return result;
}

LinkConfig parse_link_settings(std::string_view text, const std::string& default_device_name) {
    const json config = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (config.is_discarded()) throw std::invalid_argument("it is not valid JSON");
    if (!config.is_object()) throw std::invalid_argument("it must be a JSON object");
    for (const char* name : {"connect", "certificate", "private_key", "peer_certificate"}) {
        if (config.contains(name)) {
            throw std::invalid_argument("pairing replaced \"" + std::string(name) +
                                        "\": remove it and pair the PCs (docs/pairing.md)");
        }
    }
    LinkConfig result;
    result.role = ListenOn{};
    result.device_name = config.contains("device_name") ? text_field(config, "device_name") : default_device_name;
    if (config.contains("listen")) {
        const json& port = config.at("listen");
        if (!port.is_number_integer()) throw std::invalid_argument("\"listen\" must be a port number");
        result.role = ListenOn{checked_port(port.get<long long>())};
    }
    if (config.contains("layout")) parse_layout(object_field(config, "layout"), result);
    if (config.contains("hotkeys")) parse_hotkeys(object_field(config, "hotkeys"), result);
    parse_switching(config, result);
    if (config.contains("share_clipboard")) {
        const json& share = config.at("share_clipboard");
        if (!share.is_boolean()) throw std::invalid_argument("\"share_clipboard\" must be true or false");
        result.share_clipboard = share.get<bool>();
    }
    return result;
}

std::optional<HidUsage> parse_lock_key(std::string_view name) {
    if (name == "Scroll Lock") return hid::scroll_lock;
    if (name == "Pause") return hid::pause;
    if (name == "none") return std::nullopt;
    throw std::invalid_argument("\"lock_key\" must be \"Scroll Lock\", \"Pause\" or \"none\"");
}

std::string_view lock_key_name(std::optional<HidUsage> key) {
    if (key == hid::scroll_lock) return "Scroll Lock";
    if (key == hid::pause) return "Pause";
    return "none";
}

}  // namespace edgecross::core
