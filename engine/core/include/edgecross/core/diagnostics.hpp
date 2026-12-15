#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/core/log.hpp"
#include "edgecross/core/peer_link.hpp"

// "Export diagnostics" (docs/diagnostics.md): one file for a bug report, with
// the logs, the versions and the settings, without the names of the devices,
// their addresses, the user's folder or any certificate.
namespace edgecross::core {

struct DiagnosticsInput {
    std::string version;   // of the engine
    std::string system;    // such as "Ubuntu 26.04 LTS"
    std::int64_t created_at = 0;  // milliseconds since 1970
    std::string this_device;
    std::vector<std::string> other_devices;  // the paired ones
    std::string home;  // the user's folder, replaced by "~"
    // Settings files by name, such as "link.json", as they are on disk.
    std::vector<std::pair<std::string, std::string>> files;
    // Log files by name, oldest first.
    std::vector<std::pair<std::string, std::string>> logs;
};

// Replaces the device names (whole words only, longest first) by "this PC",
// "PC 1", "PC 2" and so on, IP addresses by "<address>" and the home folder
// by "~".
class Anonymiser {
public:
    explicit Anonymiser(const DiagnosticsInput& input);
    [[nodiscard]] std::string operator()(std::string text) const;

private:
    std::vector<std::pair<std::string, std::string>> names_;  // longest first
    std::string home_;
};

// The file "Export diagnostics" saves. Settings files that are JSON stay JSON
// (anonymised); the others are included as anonymised text.
[[nodiscard]] nlohmann::json diagnostics(const DiagnosticsInput& input);

// Registers "diagnostics.export" (docs/ipc.md), which answers diagnostics(gather()).
void register_diagnostics_method(JsonRpcDispatcher& dispatcher, std::function<DiagnosticsInput()> gather);

// What the log says when the link changes: connections, switches, the lock and
// problems. Empty when nothing worth logging changed.
struct LogEntry {
    LogLevel level = LogLevel::info;
    std::string text;
    friend bool operator==(const LogEntry&, const LogEntry&) = default;
};
[[nodiscard]] std::vector<LogEntry> link_changes(const LinkState& before, const LinkState& after);

}  // namespace edgecross::core
