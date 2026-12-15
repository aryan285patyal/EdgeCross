#include "edgecross/core/tray.hpp"

#include <algorithm>
#include <cmath>

namespace edgecross::core {

namespace {

std::string status_text(const EngineStatus& status) {
    if (status.problem) return status.problem->title;
    if (!status.set_up) return "Not set up yet";
    switch (status.link.phase) {
        case LinkState::Phase::disconnected: return "Not connected";
        case LinkState::Phase::connected: return "Connected to " + status.link.peer;
        case LinkState::Phase::controlling: return "Controlling " + status.link.peer;
        case LinkState::Phase::controlled: return "Controlled by " + status.link.peer;
    }
    return {};
}

// The icon is designed on a 16 x 16 grid.
constexpr double grid = 16;

struct Box {
    double left, top, right, bottom;

    [[nodiscard]] bool contains(double x, double y) const {
        return x >= left && x < right && y >= top && y < bottom;
    }
};

bool on_outline(const Box& box, double line, double x, double y) {
    const Box inside{box.left + line, box.top + line, box.right - line, box.bottom - line};
    return box.contains(x, y) && !inside.contains(x, y);
}

constexpr Box left_screen{0, 4, 7, 12};
constexpr Box right_screen{6, 2, 16, 14};
constexpr Box shared_edge{6, 4, 8, 12};

constexpr std::uint32_t transparent = 0;

std::uint32_t color_at(TrayIcon icon, bool dark_background, double line, double x, double y) {
    const std::uint32_t ink = dark_background ? 0xFFFFFFFF : 0xFF1B1E25;
    const std::uint32_t faint = dark_background ? 0xA0FFFFFF : 0xA01B1E25;
    const std::uint32_t blue = dark_background ? 0xFF9DB0FF : 0xFF2746D8;
    const std::uint32_t red = dark_background ? 0xFFFF7A70 : 0xFFB3261E;

    if (icon == TrayIcon::problem) {
        const double distance = std::hypot(x - 12, y - 12);
        if (distance < 4) return red;
        if (distance < 5) return transparent;  // a gap, so that the dot stands out
    }
    if (icon == TrayIcon::connected && shared_edge.contains(x, y)) return blue;
    if (on_outline(left_screen, line, x, y) || on_outline(right_screen, line, x, y)) {
        return icon == TrayIcon::disconnected ? faint : ink;
    }
    return transparent;
}

}  // namespace

TrayView tray_view(const EngineStatus& status) {
    const bool connected = status.link.phase != LinkState::Phase::disconnected;
    TrayView view;
    view.icon = status.problem ? TrayIcon::problem
                : connected             ? TrayIcon::connected
                                        : TrayIcon::disconnected;
    view.status = status_text(status);
    view.items.push_back({view.status, std::nullopt, false, {}});
    if (!status.notice.empty()) view.items.push_back({status.notice, std::nullopt, false, {}});
    if (status.problem) {
        view.items.push_back({"What happened?", TrayAction::show_problem, true, {}});
        const Fix& fix = status.problem->fix;
        if (fix.action == FixAction::try_again) view.items.push_back({fix.label, TrayAction::try_again, true, {}});
        if (fix.action == FixAction::ask_other_device) {
            view.items.push_back({fix.label, TrayAction::ask_other_device, true, {}});
        }
    }
    view.items.push_back({});
    // Two actions, so that a click does what the menu showed even if the lock
    // changed while it was open.
    const bool locked = status.link.locked.value_or(false);
    view.items.push_back({"Keep the cursor on this screen", locked ? TrayAction::unlock : TrayAction::lock,
                          connected && status.link.locked.has_value(), locked});
    view.items.push_back({"Open settings", TrayAction::open_settings, true, {}});
    view.items.push_back({});
    view.items.push_back({"Quit EdgeCross", TrayAction::quit, true, {}});
    return view;
}

bool deserves_notification(const std::optional<Problem>& last_notified, const std::optional<Problem>& now) {
    return now && (!last_notified || last_notified->kind != now->kind ||
                   last_notified->on_other_device != now->on_other_device);
}

Image draw_tray_icon(TrayIcon icon, int size, bool dark_background) {
    constexpr int samples = 4;  // per pixel and direction, for smooth edges
    const double pixel = grid / size;
    const double line = std::max(1.0, std::floor(1.5 / pixel)) * pixel;  // whole pixels look sharp
    Image image{size, {}};
    image.pixels.reserve(static_cast<std::size_t>(size * size));
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            std::uint32_t alpha = 0, red = 0, green = 0, blue = 0;
            for (int sample = 0; sample < samples * samples; ++sample) {
                const double dx = (sample % samples + 0.5) / samples;
                const double dy = (sample / samples + 0.5) / samples;
                const std::uint32_t color =
                    color_at(icon, dark_background, line, (x + dx) * pixel, (y + dy) * pixel);
                const std::uint32_t a = color >> 24;
                alpha += a;
                red += a * (color >> 16 & 0xFF);
                green += a * (color >> 8 & 0xFF);
                blue += a * (color & 0xFF);
            }
            const std::uint32_t weight = std::max(alpha, 1U);
            image.pixels.push_back(alpha / (samples * samples) << 24 | red / weight << 16 | green / weight << 8 |
                                   blue / weight);
        }
    }
    return image;
}

}  // namespace edgecross::core
