#include "edgecross/core/paired_devices.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <utility>

#include "edgecross/core/pem.hpp"

namespace edgecross::core {

namespace {

using nlohmann::json;

std::string text_of(const json& device, const char* name) {
    const auto field = device.find(name);
    if (field == device.end() || !field->is_string() || field->get_ref<const std::string&>().empty()) {
        throw std::invalid_argument("a device has no \"" + std::string(name) + "\"");
    }
    return field->get<std::string>();
}

}  // namespace

std::string device_id(const Bytes& certificate) { return to_hex(sha256(certificate)).substr(0, 16); }

std::vector<PairedDevice> parse_paired_devices(std::string_view text) {
    const json file = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (file.is_discarded()) throw std::invalid_argument("it is not valid JSON");
    const auto list = file.is_object() ? file.find("devices") : file.end();
    if (list == file.end() || !list->is_array()) throw std::invalid_argument("it needs a list of \"devices\"");
    std::vector<PairedDevice> devices;
    for (const json& entry : *list) {
        if (!entry.is_object()) throw std::invalid_argument("every device must be a JSON object");
        PairedDevice device;
        device.name = text_of(entry, "name");
        try {
            device.certificate = decode_base64(text_of(entry, "certificate"));
        } catch (const std::invalid_argument&) {
            throw std::invalid_argument("the certificate of " + device.name + " is not valid base64");
        }
        if (device.certificate.empty()) throw std::invalid_argument("the certificate of " + device.name + " is empty");
        if (entry.contains("address")) {
            try {
                device.address = parse_device_address(text_of(entry, "address"));
            } catch (const std::invalid_argument& error) {
                throw std::invalid_argument("the address of " + device.name + ": " + error.what());
            }
        }
        add_paired_device(devices, std::move(device));
    }
    return devices;
}

std::string paired_devices_json(const std::vector<PairedDevice>& devices) {
    json list = json::array();
    for (const PairedDevice& device : devices) {
        json entry{{"name", device.name}, {"certificate", encode_base64(device.certificate)}};
        if (device.address) entry["address"] = format_device_address(*device.address);
        list.push_back(std::move(entry));
    }
    return json{{"devices", std::move(list)}}.dump(2) + "\n";
}

void add_paired_device(std::vector<PairedDevice>& devices, PairedDevice device) {
    std::erase_if(devices, [&](const PairedDevice& old) { return old.certificate == device.certificate; });
    devices.push_back(std::move(device));
}

std::optional<PairedDevice> remove_paired_device(std::vector<PairedDevice>& devices, std::string_view id) {
    const auto found =
        std::find_if(devices.begin(), devices.end(), [&](const PairedDevice& d) { return device_id(d.certificate) == id; });
    if (found == devices.end()) return std::nullopt;
    PairedDevice removed = std::move(*found);
    devices.erase(found);
    return removed;
}

namespace {

// The four numbers of a dotted IPv4 address.
std::optional<std::array<int, 4>> ipv4_parts(const std::string& text) {
    std::array<int, 4> parts{};
    std::size_t at = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            if (at >= text.size() || text[at] != '.') return std::nullopt;
            ++at;
        }
        const char* begin = text.data() + at;
        const auto [end, error] = std::from_chars(begin, text.data() + text.size(), parts[i]);
        if (error != std::errc() || end == begin || end - begin > 3 || parts[i] > 255) return std::nullopt;
        at = static_cast<std::size_t>(end - text.data());
    }
    if (at != text.size()) return std::nullopt;
    return parts;
}

bool in_local_network(const std::string& text) {
    const auto parts = ipv4_parts(text);
    if (!parts) return false;
    const auto [a, b, c, d] = *parts;
    (void)c;
    (void)d;
    return a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 169 && b == 254);
}

}  // namespace

std::optional<ConnectTo> followed_address(const ConnectTo& stored, const std::string& heard_ip,
                                          std::uint16_t heard_port) {
    if (heard_port == 0 || !in_local_network(stored.host) || !in_local_network(heard_ip)) return std::nullopt;
    ConnectTo heard{heard_ip, heard_port};
    if (heard == stored) return std::nullopt;
    return heard;
}

}  // namespace edgecross::core
