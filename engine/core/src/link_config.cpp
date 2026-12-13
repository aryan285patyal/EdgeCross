#include "edgecross/core/link_config.hpp"

#include <charconv>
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
        throw std::invalid_argument("the port in \"connect\" is not a number");
    }
    return checked_port(port);
}

// "host", "host:port", "[ipv6]", "[ipv6]:port" or a bare IPv6 address.
ConnectTo parse_address(std::string_view address) {
    ConnectTo result;
    std::string_view rest;
    if (address.starts_with('[')) {
        const auto close = address.find(']');
        if (close == std::string_view::npos) throw std::invalid_argument("\"connect\" has a [ without a ]");
        result.host = address.substr(1, close - 1);
        rest = address.substr(close + 1);
    } else if (address.find(':') != address.rfind(':')) {
        result.host = address;
    } else {
        const auto colon = address.find(':');
        result.host = address.substr(0, colon);
        if (colon != std::string_view::npos) rest = address.substr(colon);
    }
    if (result.host.empty()) throw std::invalid_argument("\"connect\" has no host name or IP address");
    if (!rest.empty()) {
        if (rest.front() != ':') throw std::invalid_argument("\"connect\" must look like host:port");
        result.port = parse_port(rest.substr(1));
    }
    return result;
}

std::variant<ConnectTo, ListenOn> parse_role(const json& config) {
    const bool connects = config.contains("connect");
    if (connects == config.contains("listen")) {
        throw std::invalid_argument("it needs either \"connect\" or \"listen\"");
    }
    if (connects) return parse_address(text_field(config, "connect"));
    const json& port = config.at("listen");
    if (!port.is_number_integer()) throw std::invalid_argument("\"listen\" must be a port number");
    return ListenOn{checked_port(port.get<long long>())};
}

}  // namespace

LinkConfig parse_link_config(std::string_view text, const std::filesystem::path& directory) {
    const json config = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (config.is_discarded()) throw std::invalid_argument("it is not valid JSON");
    if (!config.is_object()) throw std::invalid_argument("it must be a JSON object");
    return {parse_role(config), text_field(config, "device_name"), path_field(config, "certificate", directory),
            path_field(config, "private_key", directory), path_field(config, "peer_certificate", directory)};
}

}  // namespace edgecross::core
