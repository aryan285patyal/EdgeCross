#include "edgecross/core/monitor.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace edgecross::core {

namespace {

constexpr double millimetres_per_inch = 25.4;

bool usable(Size size) {
    return std::isfinite(size.width) && std::isfinite(size.height) && size.width > 0 && size.height > 0;
}

// Some monitors fill in their aspect ratio instead of their size.
bool is_aspect_ratio(Size mm) {
    const double longer = std::max(mm.width, mm.height);
    const double shorter = std::min(mm.width, mm.height);
    for (const double unit : {1.0, 10.0, 100.0}) {
        if (longer == 16 * unit && (shorter == 9 * unit || shorter == 10 * unit)) return true;
    }
    return false;
}

}  // namespace

Size physical_size(Size pixels, Size reported_mm, double pixels_per_inch) {
    const bool rotated = (pixels.width > pixels.height) != (reported_mm.width > reported_mm.height);
    if (rotated) std::swap(reported_mm.width, reported_mm.height);
    if (usable(reported_mm) && !is_aspect_ratio(reported_mm)) {
        // Pixels are (almost) square, so both shapes must be similar.
        const double stretch =
            (pixels.width / pixels.height) / (reported_mm.width / reported_mm.height);
        if (stretch > 0.8 && stretch < 1.25) return reported_mm;
    }
    const double millimetres_per_pixel = millimetres_per_inch / pixels_per_inch;
    return {std::round(pixels.width * millimetres_per_pixel), std::round(pixels.height * millimetres_per_pixel)};
}

v1::MonitorInfo to_wire(const DeviceMonitors& monitors) {
    v1::MonitorInfo info;
    info.set_exact_pointer(monitors.exact_pointer);
    for (const Monitor& monitor : monitors.monitors) {
        v1::Monitor& out = *info.add_monitors();
        out.set_name(monitor.name);
        out.mutable_origin()->set_x(monitor.origin.x);
        out.mutable_origin()->set_y(monitor.origin.y);
        out.set_width(monitor.pixels.width);
        out.set_height(monitor.pixels.height);
        out.set_width_mm(monitor.millimetres.width);
        out.set_height_mm(monitor.millimetres.height);
    }
    return info;
}

DeviceMonitors from_wire(const v1::MonitorInfo& info) {
    DeviceMonitors result;
    result.exact_pointer = info.exact_pointer();
    for (const v1::Monitor& in : info.monitors()) {
        Monitor monitor{in.name(),
                        {in.origin().x(), in.origin().y()},
                        {in.width(), in.height()},
                        {in.width_mm(), in.height_mm()}};
        if (std::isfinite(monitor.origin.x) && std::isfinite(monitor.origin.y) && usable(monitor.pixels) &&
            usable(monitor.millimetres) && monitor.pixels.width >= 1 && monitor.pixels.height >= 1) {
            result.monitors.push_back(std::move(monitor));
        }
    }
    return result;
}

std::string describe(const std::vector<Monitor>& monitors) {
    std::string text;
    for (const Monitor& monitor : monitors) {
        if (!text.empty()) text += ", ";
        text += monitor.name + " (" + std::to_string(std::lround(monitor.millimetres.width)) + " x " +
                std::to_string(std::lround(monitor.millimetres.height)) + " mm)";
    }
    return text.empty() ? "none" : text;
}

}  // namespace edgecross::core
