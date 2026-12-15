#pragma once

#include <functional>
#include <string>
#include <vector>

#include "edgecross/core/json_rpc.hpp"
#include "edgecross/core/shared_layout.hpp"

namespace edgecross::core {

// A device as the layout editor shows it.
struct LayoutDevice {
    std::string name;
    bool here = false;       // the device this engine runs on
    bool connected = false;  // the other device, while the link is up
    std::vector<Monitor> monitors;
};

// What the layout editor shows (docs/layout.md).
struct LayoutView {
    std::vector<LayoutDevice> devices;  // this device first
    SharedLayout layout;
};

struct LayoutApi {
    std::function<LayoutView()> view;
    // Saves placements the user made here, and shares them.
    std::function<void(const LayoutConfig& config)> edit;
};

// Registers "layout.get" and "layout.set" (docs/ipc.md). Placements that
// overlap are refused with -32602 and a sentence for the user.
void register_layout_methods(JsonRpcDispatcher& dispatcher, LayoutApi api);

}  // namespace edgecross::core
