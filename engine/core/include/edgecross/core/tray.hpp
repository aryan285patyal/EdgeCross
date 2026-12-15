#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "edgecross/core/monitor_watch.hpp"
#include "edgecross/core/peer_link.hpp"

// What the tray icon shows. The OS-specific parts, in engine/platform, only
// put it on the screen.
namespace edgecross::core {

struct EngineStatus {
    bool set_up = false;  // there is a link to run
    LinkState link;
    std::optional<Problem> problem;  // what keeps the devices from sharing, on either of them
    std::string notice;              // something else the user should know; may be empty
};

// Numbers stay the same: the Linux menu uses them as item ids.
enum class TrayAction { lock, unlock, try_again, open_settings, quit, show_problem, ask_other_device, show_layout };

struct TrayItem {
    std::string text;                  // empty: a line between groups
    std::optional<TrayAction> action;  // none: only text
    bool enabled = true;
    std::optional<bool> checked;  // set: shown with a check mark, or room for one

    friend bool operator==(const TrayItem&, const TrayItem&) = default;
};

enum class TrayIcon { disconnected, connected, problem };

struct TrayView {
    TrayIcon icon = TrayIcon::disconnected;
    std::string status;
    std::vector<TrayItem> items;

    friend bool operator==(const TrayView&, const TrayView&) = default;
};

[[nodiscard]] TrayView tray_view(const EngineStatus& status);

// A square picture. Each pixel is 0xAARRGGBB, not premultiplied, in rows from
// the top.
struct Image {
    int size = 0;
    std::vector<std::uint32_t> pixels;

    [[nodiscard]] std::uint32_t at(int x, int y) const { return pixels[static_cast<std::size_t>(y * size + x)]; }
};

// Two screens that touch, for a dark or a light task bar.
[[nodiscard]] Image draw_tray_icon(TrayIcon icon, int size, bool dark_background);

// An icon in the OS's tray, for as long as it exists.
class Tray {
public:
    using ActionHandler = std::function<void(TrayAction)>;  // called on the tray's own thread

    virtual ~Tray() = default;
    // Thread-safe.
    virtual void show(const TrayView& view) = 0;
    // Shows the OS's own notification, which replaces the one shown before.
    // Clicking it calls the handler with TrayAction::show_problem. Thread-safe.
    virtual void notify(const Problem& problem) = 0;
    // Shows a notification that is no problem, such as about a monitor that
    // was unplugged. Clicking it calls the handler with TrayAction::show_layout.
    // Thread-safe.
    virtual void inform(const Notice& notice) = 0;
};

// Whether `now` deserves a notification, after `last_notified`: only a
// different problem does. The caller forgets `last_notified` once sharing
// works again, so that retrying every few seconds never floods the screen.
[[nodiscard]] bool deserves_notification(const std::optional<Problem>& last_notified,
                                         const std::optional<Problem>& now);

}  // namespace edgecross::core
