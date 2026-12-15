#include "edgecross/core/diagnostics.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace edgecross::core {

namespace {

bool word_character(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }

// Replaces `from` by `to` where it is not part of a longer word.
std::string replace_word(const std::string& text, const std::string& from, const std::string& to) {
    std::string result;
    std::size_t start = 0;
    for (std::size_t found = text.find(from); found != std::string::npos; found = text.find(from, found + 1)) {
        const bool before = found > 0 && word_character(text[found - 1]) && word_character(from.front());
        const std::size_t end = found + from.size();
        const bool after = end < text.size() && word_character(text[end]) && word_character(from.back());
        if (before || after || found < start) continue;
        result.append(text, start, found - start);
        result += to;
        start = end;
    }
    result.append(text, start, std::string::npos);
    return result;
}

// Replaces every string in a JSON value, keys too.
nlohmann::json anonymise_json(const nlohmann::json& value, const Anonymiser& anonymise) {
    if (value.is_string()) return anonymise(value.get<std::string>());
    if (value.is_array()) {
        nlohmann::json result = nlohmann::json::array();
        for (const auto& item : value) result.push_back(anonymise_json(item, anonymise));
        return result;
    }
    if (value.is_object()) {
        nlohmann::json result = nlohmann::json::object();
        for (const auto& [key, item] : value.items()) {
            const bool secret = key == "certificate";
            result[anonymise(key)] = secret ? nlohmann::json("<removed>") : anonymise_json(item, anonymise);
        }
        return result;
    }
    return value;
}

}  // namespace

Anonymiser::Anonymiser(const DiagnosticsInput& input) : home_(input.home) {
    if (!input.this_device.empty()) names_.emplace_back(input.this_device, "this PC");
    int number = 0;
    for (const std::string& name : input.other_devices) {
        if (name.empty() || name == input.this_device) continue;
        names_.emplace_back(name, "PC " + std::to_string(++number));
    }
    std::stable_sort(names_.begin(), names_.end(),
                     [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
}

std::string Anonymiser::operator()(std::string text) const {
    // The home folder first: it often holds the user's name, which can be the device name too.
    if (home_.size() > 1) {
        for (std::size_t found = text.find(home_); found != std::string::npos; found = text.find(home_, found + 1)) {
            text.replace(found, home_.size(), "~");
        }
    }
    static const std::regex ipv4(R"(\b\d{1,3}(\.\d{1,3}){3}\b)");
    // Three colons or more, or "::", so times such as 09:30:00 and names such as core::Tray stay.
    static const std::regex ipv6(
        R"((^|[^\w:.])([0-9A-Fa-f]{1,4}(:[0-9A-Fa-f]{1,4}){3,7}|([0-9A-Fa-f]{1,4}(:[0-9A-Fa-f]{1,4})*)?::)"
        R"([0-9A-Fa-f]{1,4}(:[0-9A-Fa-f]{1,4})*)\b)");
    text = std::regex_replace(text, ipv4, "<address>");
    text = std::regex_replace(text, ipv6, "$1<address>");
    for (const auto& [name, label] : names_) text = replace_word(text, name, label);
    return text;
}

nlohmann::json diagnostics(const DiagnosticsInput& input) {
    const Anonymiser anonymise(input);
    nlohmann::json files = nlohmann::json::object();
    for (const auto& [name, text] : input.files) {
        const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
        files[name] = parsed.is_discarded() ? nlohmann::json(anonymise(text)) : anonymise_json(parsed, anonymise);
    }
    nlohmann::json logs = nlohmann::json::object();
    for (const auto& [name, text] : input.logs) logs[name] = anonymise(text);
    return {{"format", 1},
            {"createdAt", input.created_at},
            {"engine", {{"version", input.version}, {"system", input.system}}},
            {"pairedDevices", input.other_devices.size()},
            {"anonymised",
             "Device names are replaced by \"this PC\" and \"PC 1\", \"PC 2\"..., IP addresses by \"<address>\" and "
             "the home folder by \"~\". Certificates and the local API key are left out."},
            {"files", std::move(files)},
            {"logs", std::move(logs)}};
}

void register_diagnostics_method(JsonRpcDispatcher& dispatcher, std::function<DiagnosticsInput()> gather) {
    dispatcher.register_method("diagnostics.export", [gather = std::move(gather)](const nlohmann::json&) {
        try {
            return diagnostics(gather());
        } catch (const std::runtime_error& error) {
            throw JsonRpcError(rpc_error::internal_error, error.what());
        }
    });
}

std::vector<LogEntry> link_changes(const LinkState& before, const LinkState& after) {
    using Phase = LinkState::Phase;
    std::vector<LogEntry> entries;
    if (before.phase != after.phase || before.peer != after.peer) {
        const std::string& peer = after.peer.empty() ? before.peer : after.peer;
        switch (after.phase) {
            case Phase::disconnected:
                if (!before.peer.empty()) entries.push_back({LogLevel::info, "Disconnected from " + before.peer + "."});
                break;
            case Phase::connected:
                if (before.phase == Phase::controlling) {
                    entries.push_back({LogLevel::info, "Switched back from " + peer + "."});
                } else if (before.phase == Phase::controlled) {
                    entries.push_back({LogLevel::info, peer + " switched back."});
                } else {
                    entries.push_back({LogLevel::info, "Connected to " + peer + "."});
                }
                break;
            case Phase::controlling:
                entries.push_back({LogLevel::info, "Switched to " + peer + "."});
                break;
            case Phase::controlled:
                entries.push_back({LogLevel::info, peer + " switched to this device."});
                break;
        }
    }
    if (before.locked && after.locked && *before.locked != *after.locked) {
        entries.push_back({LogLevel::info, *after.locked ? "The pointer is locked." : "The pointer is unlocked."});
    }
    if (after.problem && after.problem != before.problem) {
        const std::string where = after.problem->on_other_device ? " (on the other device)" : "";
        entries.push_back({LogLevel::warning, after.problem->title + where});
    } else if (!after.problem && before.problem) {
        entries.push_back({LogLevel::info, "The problem is gone: " + before.problem->title});
    }
    return entries;
}

}  // namespace edgecross::core
