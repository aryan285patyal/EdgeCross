#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edgecross/core/monitor.hpp"

namespace edgecross::core {

// Devices are numbered within a layout. The first is always the device this
// engine runs on. There is only one other device so far (D22).
using DeviceIndex = std::size_t;
inline constexpr DeviceIndex this_device = 0;
inline constexpr DeviceIndex other_device = 1;

struct PlacedMonitor {
    DeviceIndex device = this_device;
    Monitor monitor;
    Point at;  // top-left corner on the canvas, in millimetres
};

enum class Edge { left, right, top, bottom };

// A place on the canvas, on one of the monitors.
struct CanvasPosition {
    std::size_t monitor = 0;  // index into Layout::monitors()
    Point at;                 // millimetres
};

// Where monitors of two different devices touch, so the pointer can cross.
struct DeviceCrossing {
    std::size_t here = 0;   // a monitor of this device, as an index into Layout::monitors()
    Edge edge = Edge::right;  // of `here`
    std::size_t there = 0;  // a monitor of the other device
    friend bool operator==(const DeviceCrossing&, const DeviceCrossing&) = default;
};

struct CrossingRules {
    // Whether the pointer may move to a monitor of another device.
    bool change_device = true;
    // This close to the end of an edge, the pointer does not change device.
    // In pixels of the monitor it leaves.
    double dead_corner = 0;
};

// The monitors of all devices on one canvas (design decision D8).
//
// The canvas is measured in millimetres, so things line up the way the real
// screens do: a pointer that leaves one screen enters the next at the same
// height above the desk, whatever the resolutions and scaling settings are.
// Immutable, so threads can share one.
class Layout {
public:
    // Monitors this close together count as touching, because sizes are only
    // known to the millimetre.
    static constexpr double touching = 1.0;

    // Throws std::invalid_argument, naming the monitors, if two overlap.
    explicit Layout(std::vector<PlacedMonitor> monitors);

    [[nodiscard]] const std::vector<PlacedMonitor>& monitors() const noexcept { return monitors_; }
    [[nodiscard]] DeviceIndex device_of(const CanvasPosition& position) const {
        return monitors_[position.monitor].device;
    }

    // The monitor that touches `edge` of `monitor` at `along`: a canvas y for
    // the left and right edges, a canvas x for the top and bottom ones. It may
    // be up to `touching` past the part where they touch.
    [[nodiscard]] std::optional<std::size_t> neighbour(std::size_t monitor, Edge edge, double along) const;

    // Whether the pointer can cross anywhere between two different devices.
    [[nodiscard]] bool connects_devices() const;
    // Every place where a monitor of this device touches one of the other device.
    [[nodiscard]] std::vector<DeviceCrossing> crossings() const;

    // The device's monitor called `name`.
    [[nodiscard]] std::optional<std::size_t> find(DeviceIndex device, std::string_view name) const;
    // Where `position` on `before` is on this layout: on the same monitor, at
    // the same place relative to its size, so a new resolution or placement
    // keeps the pointer where it was on the screen. Empty if the monitor is gone.
    [[nodiscard]] std::optional<CanvasPosition> carry_over(const Layout& before, const CanvasPosition& position) const;

    // Where a device's desktop pixel is on the canvas, if it is on one of the
    // device's monitors.
    [[nodiscard]] std::optional<CanvasPosition> locate(DeviceIndex device, Point pixel) const;
    // The desktop pixel of the monitor's device at this place; always on the monitor.
    [[nodiscard]] Point pixel_at(const CanvasPosition& position) const;

    // The middle of the device's first monitor, if it has one.
    [[nodiscard]] std::optional<CanvasPosition> centre_of(DeviceIndex device) const;
    [[nodiscard]] Size millimetres_per_pixel(std::size_t monitor) const;

    // Moves the pointer by `delta` millimetres. Where an edge touches another
    // monitor it goes on there, if the rules allow it; otherwise it slides
    // along the edge.
    [[nodiscard]] CanvasPosition move(CanvasPosition from, Point delta, const CrossingRules& rules) const;

private:
    [[nodiscard]] bool may_cross(std::size_t from, std::size_t to, Edge edge, double along,
                                 const CrossingRules& rules) const;

    std::vector<PlacedMonitor> monitors_;
};

// Where the user put each monitor, from the link file until the layout editor
// (issue #12) replaces it.
struct LayoutConfig {
    struct Placement {
        std::string device;
        std::string monitor;
        Point at;  // millimetres
    };
    std::vector<Placement> placements;
};

struct ComposedLayout {
    std::shared_ptr<const Layout> layout;  // null if the pointer cannot cross between the devices
    std::vector<std::string> problems;     // sentences for the user
};

// Puts the real monitors of this device and the other one in the places the
// user chose.
[[nodiscard]] ComposedLayout compose_layout(const LayoutConfig& config, const std::string& this_name,
                                            const std::vector<Monitor>& this_monitors,
                                            const std::string& other_name,
                                            const std::vector<Monitor>& other_monitors);

}  // namespace edgecross::core
