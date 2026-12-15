#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edgecross/core/layout.hpp"
#include "edgecross/core/monitor.hpp"
#include "edgecross/v1/peer.pb.h"

namespace edgecross::core {

// The layout from the layout editor, which every paired device keeps a copy of
// (docs/layout.md, design decision D21).
struct SharedLayout {
    LayoutConfig config;
    std::uint64_t edited_at_ms = 0;  // milliseconds since 1970 (UTC); 0: never edited
    std::string edited_by;           // the device it was edited on

    [[nodiscard]] bool edited() const { return edited_at_ms != 0; }
};

bool operator==(const LayoutConfig::Placement& a, const LayoutConfig::Placement& b);
bool operator==(const SharedLayout& a, const SharedLayout& b);

// Whether `candidate` replaces `current`: the newest edit wins. At the same
// moment, the device name that sorts last wins, so both devices agree.
[[nodiscard]] bool replaces(const SharedLayout& candidate, const SharedLayout& current);

[[nodiscard]] v1::LayoutUpdate to_wire(const SharedLayout& layout);
[[nodiscard]] SharedLayout from_wire(const v1::LayoutUpdate& update);

// The monitors each device had when it was last connected, by device name, so
// that the editor can show a device that is away.
using KnownMonitors = std::map<std::string, std::vector<Monitor>>;

// layout.json in the settings folder: the shared layout and the known
// monitors. Throws std::invalid_argument with a message that names the problem.
struct LayoutFile {
    SharedLayout layout;
    KnownMonitors known;
};
[[nodiscard]] LayoutFile parse_layout_file(std::string_view json);
[[nodiscard]] std::string layout_file_json(const LayoutFile& file);

// What a device learns for the layout editor while connected.
struct LayoutEvents {
    // The other device's name and monitors, after every MonitorInfo.
    std::function<void(const std::string& device, const DeviceMonitors& monitors)> peer_monitors =
        [](const std::string&, const DeviceMonitors&) {};
    // The other device's layout, after every LayoutUpdate. Keeping it if it
    // replaces the own one is the receiver's job.
    std::function<void(const SharedLayout& layout)> received = [](const SharedLayout&) {};
};

// Checks placements from the editor against the monitors they name. Returns a
// sentence for the user if they cannot be used: a monitor placed twice, or two
// that overlap. Placements of unknown monitors are not checked.
[[nodiscard]] std::optional<std::string> check_placements(const LayoutConfig& config, const KnownMonitors& monitors);

}  // namespace edgecross::core
