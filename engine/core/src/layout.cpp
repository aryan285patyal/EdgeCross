#include "edgecross/core/layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace edgecross::core {

namespace {

struct Rect {
    double left, top, right, bottom;
};

Rect area(const PlacedMonitor& placed) {
    const Size& size = placed.monitor.millimetres;
    return {placed.at.x, placed.at.y, placed.at.x + size.width, placed.at.y + size.height};
}

bool is_vertical(Edge edge) { return edge == Edge::left || edge == Edge::right; }

struct Span {
    double start, end;
};

// The part of `edge` of `from` that `to` touches, if any.
std::optional<Span> shared_edge(const Rect& from, Edge edge, const Rect& to) {
    double gap = 0;
    switch (edge) {
        case Edge::left: gap = from.left - to.right; break;
        case Edge::right: gap = to.left - from.right; break;
        case Edge::top: gap = from.top - to.bottom; break;
        case Edge::bottom: gap = to.top - from.bottom; break;
    }
    const Span span = is_vertical(edge) ? Span{std::max(from.top, to.top), std::min(from.bottom, to.bottom)}
                                        : Span{std::max(from.left, to.left), std::min(from.right, to.right)};
    if (std::abs(gap) > Layout::touching || span.start >= span.end) return std::nullopt;
    return span;
}

// Far less than a pixel. Makes up for rounding, which would otherwise decide
// whether a push by exactly one pixel reaches the edge.
constexpr double rounding = 1e-6;

// The fraction of `delta` after which a pointer at `position` leaves through
// `low` or `high`; infinity if it stays inside. Reaching `high` counts as
// leaving, because the last pixel ends there; reaching `low` does not.
double leaves_after(double position, double delta, double low, double high) {
    if (delta > 0 && position + delta >= high - rounding) return std::clamp((high - position) / delta, 0.0, 1.0);
    if (delta < 0 && position + delta < low - rounding) return std::clamp((low - position) / delta, 0.0, 1.0);
    return std::numeric_limits<double>::infinity();
}

}  // namespace

Layout::Layout(std::vector<PlacedMonitor> monitors) : monitors_(std::move(monitors)) {
    for (std::size_t i = 0; i < monitors_.size(); ++i) {
        for (std::size_t j = i + 1; j < monitors_.size(); ++j) {
            const Rect a = area(monitors_[i]);
            const Rect b = area(monitors_[j]);
            if (std::min(a.right, b.right) - std::max(a.left, b.left) > touching &&
                std::min(a.bottom, b.bottom) - std::max(a.top, b.top) > touching) {
                throw std::invalid_argument("the monitors " + monitors_[i].monitor.name + " and " +
                                            monitors_[j].monitor.name + " overlap");
            }
        }
    }
}

std::optional<std::size_t> Layout::neighbour(std::size_t monitor, Edge edge, double along) const {
    const Rect from = area(monitors_[monitor]);
    std::optional<std::size_t> close_by;
    for (std::size_t i = 0; i < monitors_.size(); ++i) {
        if (i == monitor) continue;
        const auto span = shared_edge(from, edge, area(monitors_[i]));
        if (!span) continue;
        if (along >= span->start && along < span->end) return i;
        // Just past the end still counts, or a pointer that slides along the
        // bottom of one monitor would get caught before the next.
        if (along >= span->start - touching && along <= span->end + touching) close_by = i;
    }
    return close_by;
}

bool Layout::connects_devices() const {
    for (const PlacedMonitor& from : monitors_) {
        for (const PlacedMonitor& to : monitors_) {
            if (from.device == to.device) continue;
            for (const Edge edge : {Edge::left, Edge::right, Edge::top, Edge::bottom}) {
                if (shared_edge(area(from), edge, area(to))) return true;
            }
        }
    }
    return false;
}

std::vector<DeviceCrossing> Layout::crossings() const {
    std::vector<DeviceCrossing> found;
    for (std::size_t here = 0; here < monitors_.size(); ++here) {
        if (monitors_[here].device != this_device) continue;
        for (std::size_t there = 0; there < monitors_.size(); ++there) {
            if (monitors_[there].device == this_device) continue;
            for (const Edge edge : {Edge::left, Edge::right, Edge::top, Edge::bottom}) {
                if (shared_edge(area(monitors_[here]), edge, area(monitors_[there]))) {
                    found.push_back({here, edge, there});
                }
            }
        }
    }
    return found;
}

std::optional<std::size_t> Layout::find(DeviceIndex device, std::string_view name) const {
    for (std::size_t i = 0; i < monitors_.size(); ++i) {
        if (monitors_[i].device == device && monitors_[i].monitor.name == name) return i;
    }
    return std::nullopt;
}

std::optional<CanvasPosition> Layout::carry_over(const Layout& before, const CanvasPosition& position) const {
    const PlacedMonitor& old = before.monitors_[position.monitor];
    const auto index = find(old.device, old.monitor.name);
    if (!index) return std::nullopt;
    const Rect from = area(old);
    const Rect to = area(monitors_[*index]);
    const auto relative = [](double at, double low, double high) {
        return high > low ? std::clamp((at - low) / (high - low), 0.0, 1.0) : 0.5;
    };
    const double x = relative(position.at.x, from.left, from.right);
    const double y = relative(position.at.y, from.top, from.bottom);
    return CanvasPosition{*index, {to.left + x * (to.right - to.left), to.top + y * (to.bottom - to.top)}};
}

std::optional<CanvasPosition> Layout::locate(DeviceIndex device, Point pixel) const {
    for (std::size_t i = 0; i < monitors_.size(); ++i) {
        const Monitor& m = monitors_[i].monitor;
        const double dx = pixel.x - m.origin.x;
        const double dy = pixel.y - m.origin.y;
        if (monitors_[i].device != device || dx < 0 || dy < 0 || dx >= m.pixels.width || dy >= m.pixels.height) {
            continue;
        }
        const Size scale = millimetres_per_pixel(i);
        return CanvasPosition{i, {monitors_[i].at.x + dx * scale.width, monitors_[i].at.y + dy * scale.height}};
    }
    return std::nullopt;
}

Point Layout::pixel_at(const CanvasPosition& position) const {
    const PlacedMonitor& placed = monitors_[position.monitor];
    const Monitor& m = placed.monitor;
    const Size scale = millimetres_per_pixel(position.monitor);
    return {m.origin.x + std::clamp((position.at.x - placed.at.x) / scale.width, 0.0, m.pixels.width - 1),
            m.origin.y + std::clamp((position.at.y - placed.at.y) / scale.height, 0.0, m.pixels.height - 1)};
}

std::optional<CanvasPosition> Layout::centre_of(DeviceIndex device) const {
    for (std::size_t i = 0; i < monitors_.size(); ++i) {
        if (monitors_[i].device != device) continue;
        const Rect r = area(monitors_[i]);
        return CanvasPosition{i, {(r.left + r.right) / 2, (r.top + r.bottom) / 2}};
    }
    return std::nullopt;
}

Size Layout::millimetres_per_pixel(std::size_t monitor) const {
    const Monitor& m = monitors_[monitor].monitor;
    return {m.millimetres.width / m.pixels.width, m.millimetres.height / m.pixels.height};
}

bool Layout::may_cross(std::size_t from, std::size_t to, Edge edge, double along,
                       const CrossingRules& rules) const {
    if (monitors_[from].device == monitors_[to].device) return true;
    if (!rules.change_device) return false;
    const Rect r = area(monitors_[from]);
    const Size scale = millimetres_per_pixel(from);
    const double start = is_vertical(edge) ? r.top : r.left;
    const double end = is_vertical(edge) ? r.bottom : r.right;
    const double corner = rules.dead_corner * (is_vertical(edge) ? scale.height : scale.width);
    return along - start >= corner && end - along >= corner;
}

CanvasPosition Layout::move(CanvasPosition from, Point delta, const CrossingRules& rules) const {
    CanvasPosition now = from;
    // Every round crosses an edge or stops moving in one direction, so this
    // ends by itself; the limit only guards against a huge delta.
    for (int round = 0; round < 64; ++round) {
        const Rect r = area(monitors_[now.monitor]);
        const double x_exit = leaves_after(now.at.x, delta.x, r.left, r.right);
        const double y_exit = leaves_after(now.at.y, delta.y, r.top, r.bottom);
        const double exit = std::min(x_exit, y_exit);
        if (exit > 1) {
            now.at.x += delta.x;
            now.at.y += delta.y;
            return now;
        }

        const bool sideways = x_exit <= y_exit;
        const Edge edge = sideways ? (delta.x > 0 ? Edge::right : Edge::left)
                                   : (delta.y > 0 ? Edge::bottom : Edge::top);
        now.at = {std::clamp(now.at.x + delta.x * exit, r.left, r.right),
                  std::clamp(now.at.y + delta.y * exit, r.top, r.bottom)};
        delta = {delta.x * (1 - exit), delta.y * (1 - exit)};

        const double along = sideways ? now.at.y : now.at.x;
        const auto next = neighbour(now.monitor, edge, along);
        if (next && may_cross(now.monitor, *next, edge, along, rules)) {
            now.monitor = *next;
            const Rect n = area(monitors_[*next]);
            switch (edge) {
                case Edge::left: now.at.x = n.right; break;
                case Edge::right: now.at.x = n.left; break;
                case Edge::top: now.at.y = n.bottom; break;
                case Edge::bottom: now.at.y = n.top; break;
            }
            now.at = {std::clamp(now.at.x, n.left, n.right), std::clamp(now.at.y, n.top, n.bottom)};
        } else if (sideways) {
            delta.x = 0;
        } else {
            delta.y = 0;
        }
    }
    return now;
}

ComposedLayout compose_layout(const LayoutConfig& config, const std::string& this_name,
                              const std::vector<Monitor>& this_monitors, const std::string& other_name,
                              const std::vector<Monitor>& other_monitors) {
    ComposedLayout result;
    if (this_name == other_name) {
        result.problems.push_back("Both PCs are called \"" + this_name +
                                  "\", so the layout cannot tell them apart. Give them different names.");
        return result;
    }
    std::vector<PlacedMonitor> placed;

    for (const LayoutConfig::Placement& place : config.placements) {
        const bool here = place.device == this_name;
        if (!here && place.device != other_name) {
            result.problems.push_back("The layout names a PC called \"" + place.device +
                                      "\", but the PCs are called \"" + this_name + "\" and \"" + other_name +
                                      "\".");
            continue;
        }
        const std::vector<Monitor>& monitors = here ? this_monitors : other_monitors;
        const auto monitor = std::find_if(monitors.begin(), monitors.end(),
                                          [&](const Monitor& m) { return m.name == place.monitor; });
        // An unplugged monitor keeps its place, for when it comes back (issue #13).
        if (monitor == monitors.end()) continue;
        placed.push_back({here ? this_device : other_device, *monitor, place.at});
    }

    const auto report_missing = [&](const std::string& device, const std::vector<Monitor>& monitors) {
        for (const Monitor& monitor : monitors) {
            const bool found = std::any_of(config.placements.begin(), config.placements.end(), [&](const auto& place) {
                return place.device == device && place.monitor == monitor.name;
            });
            if (!found) {
                result.problems.push_back("The layout does not say where " + monitor.name + " of " + device +
                                          " is, so the cursor cannot cross there.");
            }
        }
    };
    report_missing(this_name, this_monitors);
    report_missing(other_name, other_monitors);

    try {
        auto layout = std::make_shared<const Layout>(std::move(placed));
        if (layout->connects_devices()) {
            result.layout = std::move(layout);
        } else {
            result.problems.push_back("No monitor of " + this_name + " touches one of " + other_name +
                                      " in the layout, so the cursor cannot cross between them.");
        }
    } catch (const std::invalid_argument& error) {
        result.problems.push_back(std::string("The layout cannot be used: ") + error.what() + ".");
    }
    return result;
}

}  // namespace edgecross::core
