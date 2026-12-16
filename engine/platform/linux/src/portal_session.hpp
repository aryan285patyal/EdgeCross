#pragma once

// A RemoteDesktop session of the XDG desktop portal and its clipboard, called
// over D-Bus with GDBus:
//   https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.RemoteDesktop.html
//   https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.Clipboard.html
// Kept apart from libei so that the session and the clipboard can be tested
// against a fake portal.
#include <gio/gio.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edgecross/core/clipboard.hpp"
#include "edgecross/platform/portal_injector.hpp"
#include "glib_helpers.hpp"

namespace edgecross::platform {

class PortalClipboard;

namespace portal {
inline constexpr char name[] = "org.freedesktop.portal.Desktop";
inline constexpr char path[] = "/org/freedesktop/portal/desktop";
inline constexpr char clipboard[] = "org.freedesktop.portal.Clipboard";
}  // namespace portal

// The error for a session that GNOME or the user ended.
InjectionError session_closed_error();

// Everything runs on the thread that calls it: the portal's answers and
// signals wait in the session's own GLib main context until dispatch().
class PortalSession {
public:
    // CreateSession, SelectDevices (persistent, with the saved restore token),
    // SelectSources for options.share_monitors, RequestClipboard and Start.
    // Saves the new restore token and fills in the token and device parts of
    // `report`. Throws InjectionError. Returns nullptr if options.cancelled()
    // ended the wait.
    static std::unique_ptr<PortalSession> open(const RestoreTokenFile& tokens, const ConnectOptions& options,
                                               InjectorReport& report);

    ~PortalSession();  // closes the session
    PortalSession(const PortalSession&) = delete;
    PortalSession& operator=(const PortalSession&) = delete;

    // The socket to GNOME's EIS server, for libei. Throws InjectionError.
    [[nodiscard]] int connect_to_eis();

    // Handles what the portal sent, waiting up to `timeout` for something to
    // arrive. Also wakes up when `fd` (if not -1) can be read, and says so.
    bool dispatch(std::chrono::milliseconds timeout, int fd = -1);

    [[nodiscard]] bool closed() const noexcept { return closed_; }

    // nullptr if the portal did not enable the clipboard.
    [[nodiscard]] PortalClipboard* clipboard() noexcept { return clipboard_.get(); }

    [[nodiscard]] GDBusConnection* connection() const noexcept { return connection_.get(); }
    [[nodiscard]] const std::string& handle() const noexcept { return handle_; }

private:
    struct Reply;

    PortalSession();
    void connect_bus();
    bool create(const RestoreTokenFile& tokens, const ConnectOptions& options, InjectorReport& report);
    bool start(const RestoreTokenFile& tokens, const ConnectOptions& options, InjectorReport& report);
    void request_clipboard();
    Reply request(const char* interface, const char* method, const std::function<GVariant*(GVariant*)>& arguments,
                  GVariantBuilder& options, std::chrono::steady_clock::time_point deadline,
                  const std::function<bool()>& cancelled);
    guint subscribe(const char* interface, const char* signal, const char* path, GDBusSignalCallback callback,
                    gpointer data);

    GMainContext* const context_;
    GLibPtr<GDBusConnection> connection_;
    std::string request_prefix_;  // where the portal puts this connection's Request objects
    std::string handle_;          // the session's object path
    std::vector<guint> subscriptions_;
    unsigned requests_ = 0;
    bool closed_ = false;
    std::unique_ptr<PortalClipboard> clipboard_;
};

// The portal's clipboard, shared with the RemoteDesktop session. Its signals
// are handled whenever the session dispatches, and before each call here.
class PortalClipboard final : public core::Clipboard {
public:
    // Listens for the portal's clipboard signals; must exist before Start.
    explicit PortalClipboard(PortalSession& session);
    ~PortalClipboard() override;
    PortalClipboard(const PortalClipboard&) = delete;
    PortalClipboard& operator=(const PortalClipboard&) = delete;

    [[nodiscard]] std::uint64_t change_count() override;
    [[nodiscard]] core::ClipboardSnapshot read() override;
    void write(const core::ClipboardContent& content) override;

private:
    static void on_owner_changed(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                                 GVariant* arguments, gpointer self);
    static void on_transfer(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                            GVariant* arguments, gpointer self);

    [[nodiscard]] bool offered(std::string_view mime_type) const;
    std::optional<std::string> read_type(std::string_view mime_type, std::size_t limit,
                                         std::chrono::steady_clock::time_point deadline);
    void transfer(std::string_view mime_type, guint32 serial);

    PortalSession& session_;
    std::vector<guint> subscriptions_;
    std::uint64_t changes_ = 0;
    bool session_owns_ = false;           // the clipboard holds what write() put there
    std::vector<std::string> offered_;    // its MIME types while another program owns it
    core::ClipboardContent written_;      // what write() put there, for SelectionTransfer
};

}  // namespace edgecross::platform
