#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "edgecross/core/discovery.hpp"

namespace edgecross::app {

// Announces this device on the local network and lists the others, on its
// own thread (docs/discovery.md). Thread-safe.
class Discovery {
public:
    // Called on the discovery thread when a device appears or its address changes.
    using HeardReport = std::function<void(const core::NearbyDevice&)>;

    Discovery(core::Announcement self, HeardReport heard);
    // Says goodbye to the network.
    ~Discovery();
    Discovery(const Discovery&) = delete;
    Discovery& operator=(const Discovery&) = delete;

    // Starts announcing and listening, unless it runs already.
    void start();
    [[nodiscard]] bool started() const { return started_.load(); }

    // The devices heard recently. Also asks the network again soon, since
    // someone looks at the list.
    [[nodiscard]] std::vector<core::NearbyDevice> nearby();
    // Why discovery does not work, for the user; empty if it does.
    [[nodiscard]] std::string error() const;

private:
    void run();

    const core::Announcement self_;
    const HeardReport heard_;
    mutable std::mutex mutex_;
    core::NearbyDevices nearby_;
    std::string error_;
    bool hurry_ = false;
    std::atomic<bool> started_{false};
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

}  // namespace edgecross::app
