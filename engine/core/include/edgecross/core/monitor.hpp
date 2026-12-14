#pragma once

#include <optional>
#include <string>
#include <vector>

#include "edgecross/v1/peer.pb.h"

namespace edgecross::core {

struct Point {
    double x = 0;
    double y = 0;
    friend bool operator==(const Point&, const Point&) = default;
};

struct Size {
    double width = 0;
    double height = 0;
    friend bool operator==(const Size&, const Size&) = default;
};

// A monitor as its own device sees it.
struct Monitor {
    std::string name;  // what the operating system calls it, such as "DISPLAY1" or "DP-1"
    Point origin;      // top-left corner in the device's desktop pixels
    Size pixels;       // in the same desktop pixels
    Size millimetres;  // the visible area
    friend bool operator==(const Monitor&, const Monitor&) = default;
};

// What a device tells the others about its monitors (MonitorInfo).
struct DeviceMonitors {
    std::vector<Monitor> monitors;
    // Whether the device can place its pointer at an exact position.
    bool exact_pointer = false;
};

// The size of a monitor in whole millimetres. Uses the size the hardware
// reports if it makes sense. Projectors, virtual and some other monitors report
// nothing, or only their aspect ratio; then the size follows from the pixels,
// at `pixels_per_inch`. A rotated monitor reports its unrotated size, which is
// corrected here.
[[nodiscard]] Size physical_size(Size pixels, Size reported_mm, double pixels_per_inch);

[[nodiscard]] v1::MonitorInfo to_wire(const DeviceMonitors& monitors);
// Leaves out monitors whose numbers make no sense.
[[nodiscard]] DeviceMonitors from_wire(const v1::MonitorInfo& info);

// One line for the user, such as "DP-1 (597 x 336 mm), HDMI-1 (510 x 287 mm)".
[[nodiscard]] std::string describe(const std::vector<Monitor>& monitors);

}  // namespace edgecross::core
