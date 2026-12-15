#include "edgecross/core/monitor_watch.hpp"

#include <algorithm>
#include <cmath>

namespace edgecross::core {

namespace {

const Monitor* named(const std::vector<Monitor>& monitors, const std::string& name) {
    const auto found = std::find_if(monitors.begin(), monitors.end(), [&](const Monitor& m) { return m.name == name; });
    return found == monitors.end() ? nullptr : &*found;
}

// "A", "A and B", "A, B and C".
std::string join(const std::vector<std::string>& parts) {
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) text += i + 1 == parts.size() ? " and " : ", ";
        text += parts[i];
    }
    return text;
}

std::string whole(double value) { return std::to_string(static_cast<long long>(std::lround(value))); }

std::string_view edge_name(Edge edge) {
    switch (edge) {
        case Edge::left: return "left";
        case Edge::right: return "right";
        case Edge::top: return "top";
        case Edge::bottom: return "bottom";
    }
    return "";
}

bool has_place(const LayoutConfig& config, const std::string& device, const std::string& monitor) {
    return std::any_of(config.placements.begin(), config.placements.end(),
                       [&](const LayoutConfig::Placement& place) {
                           return place.device == device && place.monitor == monitor;
                       });
}

}  // namespace

bool MonitorCheck::due(Clock::time_point now) {
    if (now < next_) return false;
    next_ = now + interval_;
    return true;
}

MonitorChanges compare_monitors(const std::vector<Monitor>& before, const std::vector<Monitor>& after) {
    MonitorChanges changes;
    for (const Monitor& old : before) {
        if (named(after, old.name) == nullptr) changes.unplugged.push_back(old.name);
    }
    for (const Monitor& now : after) {
        const Monitor* old = named(before, now.name);
        if (old == nullptr) {
            changes.plugged_in.push_back(now.name);
        } else if (old->pixels != now.pixels || old->millimetres != now.millimetres) {
            changes.resized.push_back(now);
        } else if (old->origin != now.origin) {
            changes.rearranged = true;
        }
    }
    return changes;
}

Notice monitors_changed(const std::string& device, const MonitorChanges& changes, const LayoutConfig& config,
                        const Layout* layout, const std::string& other_name) {
    std::vector<std::string> sentences;
    if (!changes.unplugged.empty()) {
        sentences.push_back(join(changes.unplugged) + " of " + device +
                            (changes.unplugged.size() == 1 ? " was" : " were") + " unplugged.");
    }
    std::vector<std::string> back;
    std::vector<std::string> fresh;
    for (const std::string& name : changes.plugged_in) {
        (has_place(config, device, name) ? back : fresh).push_back(name);
    }
    if (!back.empty()) {
        sentences.push_back(join(back) + " of " + device + (back.size() == 1 ? " is" : " are") +
                            " back in " + (back.size() == 1 ? "its" : "their") + " place.");
    }
    if (!fresh.empty()) {
        sentences.push_back(join(fresh) + " of " + device + (fresh.size() == 1 ? " is" : " are") +
                            " new: drag " + (fresh.size() == 1 ? "it" : "them") +
                            " to where " + (fresh.size() == 1 ? "it stands" : "they stand") +
                            " on the Layout screen.");
    }
    for (const Monitor& monitor : changes.resized) {
        sentences.push_back(monitor.name + " of " + device + " now shows " + whole(monitor.pixels.width) + " x " +
                            whole(monitor.pixels.height) + " pixels.");
    }
    if (changes.rearranged && sentences.empty()) {
        sentences.push_back("The monitors of " + device + " were rearranged in its display settings.");
    }

    std::vector<std::string> edges;
    if (layout != nullptr) {
        for (const DeviceCrossing& crossing : layout->crossings()) {
            std::string edge = "the " + std::string(edge_name(crossing.edge)) + " edge of " +
                               layout->monitors()[crossing.here].monitor.name;
            if (std::find(edges.begin(), edges.end(), edge) == edges.end()) edges.push_back(std::move(edge));
        }
    }
    if (edges.empty()) {
        sentences.push_back("The pointer cannot cross to " + other_name +
                            " at an edge now, only with the hotkey. Arrange the monitors on the Layout screen.");
    } else {
        sentences.push_back("The pointer crosses to " + other_name + " at " + join(edges) + ".");
    }

    std::string details;
    for (const std::string& sentence : sentences) details += (details.empty() ? "" : " ") + sentence;
    return {"The monitors changed", details};
}

}  // namespace edgecross::core
