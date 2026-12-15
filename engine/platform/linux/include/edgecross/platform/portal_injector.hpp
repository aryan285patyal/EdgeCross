#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "edgecross/core/clipboard.hpp"
#include "edgecross/core/input.hpp"

namespace edgecross::platform {

class RestoreTokenFile;

// Why input injection is not available. Each kind has its own fix for the user.
class InjectionError : public std::runtime_error {
public:
    enum class Kind {
        portal_unavailable,  // no portal / RemoteDesktop / EIS support in this session
        permission_denied,   // the user declined (or ignored) the permission prompt
        session_closed,      // the user stopped sharing, or the session ended
        no_devices,          // connected, but GNOME offered no usable input devices
    };

    InjectionError(Kind kind, const std::string& message) : std::runtime_error(message), kind_(kind) {}
    [[nodiscard]] Kind kind() const noexcept { return kind_; }

private:
    Kind kind_;
};

// A rectangle of the desktop that an absolute-pointer device covers (usually
// one monitor), in logical pixels.
struct DeviceRegion {
    double x = 0, y = 0, width = 0, height = 0;
    double scale = 1;  // physical pixels per logical pixel
};

struct InjectorDevice {
    std::string name;
    std::vector<std::string> capabilities;  // "pointer", "pointer-absolute", "keyboard", ...
    std::vector<DeviceRegion> regions;
};

// What the session provided, for diagnostics and the injection findings.
struct InjectorReport {
    bool used_saved_token = false;    // a restore token was offered to the portal
    bool token_saved = false;         // the portal returned a new restore token
    bool granted_keyboard = false;    // as reported by the portal
    bool granted_pointer = false;
    std::vector<InjectorDevice> devices;
    bool absolute_pointer = false;    // some device can place the pointer exactly
    bool used_relative_fallback = false;
};

struct ConnectOptions {
    // How long to wait for the user to answer GNOME's permission dialog.
    std::chrono::seconds permission_timeout{120};
    // Also share the monitors (a screen cast nobody watches). Spike option to
    // find out whether GNOME then offers an absolute pointer.
    bool share_monitors = false;
    // Checked while waiting for GNOME and the user, so that EdgeCross can stop.
    std::function<bool()> cancelled = [] { return false; };
};

// Injects input on GNOME/Wayland through the XDG RemoteDesktop portal and libei,
// and shares the clipboard through the same portal session.
class PortalInjector final : public core::InputSink {
public:
    // Opens a RemoteDesktop session (GNOME shows its permission prompt unless
    // the saved restore token is still valid) with the portal's clipboard,
    // saves the new restore token, connects libei and waits for its input
    // devices. Throws InjectionError.
    // Returns nullptr if options.cancelled() ended the wait.
    static std::unique_ptr<PortalInjector> connect(const RestoreTokenFile& tokens,
                                                   const ConnectOptions& options);

    ~PortalInjector() override;
    PortalInjector(const PortalInjector&) = delete;
    PortalInjector& operator=(const PortalInjector&) = delete;

    [[nodiscard]] const InjectorReport& report() const noexcept;

    // Handles portal, clipboard and libei events for `duration`. Throws
    // InjectionError(session_closed) once sharing has stopped.
    void process_events_for(std::chrono::milliseconds duration);

    // The clipboard, for the thread that calls process_events_for(). nullptr if
    // the portal did not enable it (a portal without the Clipboard interface).
    // Lives as long as the injector.
    [[nodiscard]] core::Clipboard* clipboard() noexcept;

    // Whether move_to() is exact. Without an absolute pointer from GNOME it
    // moves the pointer from the top-left corner instead.
    [[nodiscard]] bool exact_pointer() const;

    void move_to(double x, double y) override;
    void move_by(double dx, double dy) override;
    void button(core::MouseButton button, bool pressed) override;
    void scroll(int dx, int dy) override;
    void key(core::HidUsage usage, bool pressed) override;

private:
    struct Impl;
    explicit PortalInjector(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace edgecross::platform
