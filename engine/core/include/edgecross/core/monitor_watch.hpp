#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include "edgecross/core/layout.hpp"
#include "edgecross/core/monitor.hpp"

// Monitors that are plugged in, unplugged or changed while the devices are
// connected (issue #13, D23). docs/layout.md describes it for people.
namespace edgecross::core {

// Something the user should know that is no problem, shown as a notification.
struct Notice {
    std::string title;
    std::string details;
    friend bool operator==(const Notice&, const Notice&) = default;
};
using NoticeReport = std::function<void(const Notice&)>;

// How often a connected device reads its monitors again.
inline constexpr std::chrono::milliseconds monitor_check_interval{2000};

// Says when to read the monitors again.
class MonitorCheck {
public:
    using Clock = std::chrono::steady_clock;

    explicit MonitorCheck(std::chrono::milliseconds interval = monitor_check_interval) : interval_(interval) {}

    // Starts counting from `now`, such as when a connection is ready.
    void restart(Clock::time_point now) { next_ = now + interval_; }
    // Whether it is time; then the next time is one interval later.
    [[nodiscard]] bool due(Clock::time_point now);

private:
    std::chrono::milliseconds interval_;
    Clock::time_point next_{};
};

struct MonitorChanges {
    std::vector<std::string> unplugged;
    std::vector<std::string> plugged_in;
    std::vector<Monitor> resized;  // now with another size in pixels or millimetres
    bool rearranged = false;       // only their places on the device's own desktop changed

    [[nodiscard]] bool any() const {
        return !unplugged.empty() || !plugged_in.empty() || !resized.empty() || rearranged;
    }
};

// What changed between two readings of the same device's monitors.
[[nodiscard]] MonitorChanges compare_monitors(const std::vector<Monitor>& before, const std::vector<Monitor>& after);

// Tells the user what changed on `device` and where the pointer crosses now.
// `layout` is the new one, null if the pointer cannot cross; `config` says
// which monitors have a place, and `other_name` is the device that the
// pointer crosses to from this one.
[[nodiscard]] Notice monitors_changed(const std::string& device, const MonitorChanges& changes,
                                      const LayoutConfig& config, const Layout* layout,
                                      const std::string& other_name);

}  // namespace edgecross::core
