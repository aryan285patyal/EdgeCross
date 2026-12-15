// The RemoteDesktop session, as libportal opened it before, but over plain
// GDBus: libportal neither offers the portal's clipboard nor shows the session
// handle that the clipboard needs.
//   1. CreateSession, then SelectDevices for a keyboard and a pointer with
//      persist_mode 2 and the saved restore token.
//   2. RequestClipboard, which only works before Start.
//   3. Start: GNOME asks the user unless the restore token is still valid.
// Methods that need the user answer through a Request object's Response signal.
#include "portal_session.hpp"

#include <gio/gunixfdlist.h>

#include <algorithm>
#include <utility>

#include "edgecross/platform/restore_token_file.hpp"

namespace edgecross::platform {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Kind = InjectionError::Kind;

constexpr char remote_desktop[] = "org.freedesktop.portal.RemoteDesktop";
constexpr char screen_cast[] = "org.freedesktop.portal.ScreenCast";
constexpr char session_interface[] = "org.freedesktop.portal.Session";
constexpr char request_interface[] = "org.freedesktop.portal.Request";

// How long GNOME gets to create the session.
constexpr auto portal_setup_timeout = 30s;
// For method calls that answer at once (the user's answer comes as a signal).
constexpr auto call_timeout = 10s;

constexpr guint32 keyboard_device = 1;
constexpr guint32 pointer_device = 2;
constexpr guint32 keyboard_and_pointer = keyboard_device | pointer_device;
constexpr guint32 monitor_sources = 1;
constexpr guint32 hidden_cursor = 1;
constexpr guint32 persist_until_revoked = 2;

// Request responses.
constexpr guint32 response_success = 0;
constexpr guint32 response_cancelled = 1;  // the user declined

int timeout_ms(Clock::duration timeout) {
    return static_cast<int>(std::clamp(std::chrono::ceil<std::chrono::milliseconds>(timeout), 1ms,
                                       std::chrono::milliseconds(call_timeout))
                                .count());
}

GVariant* vardict(GVariantBuilder& options) { return g_variant_builder_end(&options); }

// Makes `context` the thread's default while it exists, so that GDBus sends
// replies and signals there.
class ThreadDefault {
public:
    explicit ThreadDefault(GMainContext* context) : context_(context) { g_main_context_push_thread_default(context); }
    ~ThreadDefault() { g_main_context_pop_thread_default(context_); }
    ThreadDefault(const ThreadDefault&) = delete;
    ThreadDefault& operator=(const ThreadDefault&) = delete;

private:
    GMainContext* context_;
};

}  // namespace

InjectionError session_closed_error() {
    return InjectionError(Kind::session_closed,
                          "Remote control was stopped: sharing was turned off in GNOME, or the portal session ended.");
}

// How a Request ended.
struct PortalSession::Reply {
    enum class Outcome { answered, call_failed, timed_out, cancelled, closed };
    Outcome outcome = Outcome::call_failed;
    guint32 response = 2;
    GLibPtr<GVariant> results;  // a{sv}, if answered
    std::string error;          // if the call failed
};

PortalSession::PortalSession() : context_(g_main_context_new()) {}

PortalSession::~PortalSession() {
    clipboard_.reset();
    if (connection_ != nullptr) {
        for (const guint subscription : subscriptions_) {
            g_dbus_connection_signal_unsubscribe(connection(), subscription);
        }
        if (!handle_.empty() && !closed_) {
            g_dbus_connection_call(connection(), portal::name, handle_.c_str(), session_interface, "Close", nullptr,
                                   nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr);
        }
        g_dbus_connection_flush_sync(connection(), nullptr, nullptr);
        g_dbus_connection_close_sync(connection(), nullptr, nullptr);
        connection_.reset();
    }
    while (g_main_context_iteration(context_, FALSE)) {  // lets GDBus free what it left there
    }
    g_main_context_unref(context_);
}

std::unique_ptr<PortalSession> PortalSession::open(const RestoreTokenFile& tokens, const ConnectOptions& options,
                                                   InjectorReport& report) {
    std::unique_ptr<PortalSession> session(new PortalSession);
    const ThreadDefault thread_default(session->context_);
    session->connect_bus();
    if (!session->create(tokens, options, report)) return nullptr;
    session->request_clipboard();
    if (!session->start(tokens, options, report)) return nullptr;
    return session;
}

// Its own connection, so that closing it ends everything of the session.
void PortalSession::connect_bus() {
    GError* error = nullptr;
    const GLibPtr<gchar> address(g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, &error));
    if (address != nullptr) {
        connection_.reset(g_dbus_connection_new_for_address_sync(
            address.get(),
            static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                              G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, &error));
    }
    if (connection_ == nullptr) {
        throw InjectionError(Kind::portal_unavailable,
                             "Cannot reach the XDG desktop portal: " + take_error_message(error));
    }
    g_dbus_connection_set_exit_on_close(connection(), FALSE);
    // The portal names Request objects after the caller: ":1.42" becomes "1_42".
    std::string sender = g_dbus_connection_get_unique_name(connection()) + 1;
    std::ranges::replace(sender, '.', '_');
    request_prefix_ = std::string(portal::path) + "/request/" + sender + "/";
}

guint PortalSession::subscribe(const char* interface, const char* signal, const char* path,
                               GDBusSignalCallback callback, gpointer data) {
    const guint id = g_dbus_connection_signal_subscribe(connection(), portal::name, interface, signal, path, nullptr,
                                                        G_DBUS_SIGNAL_FLAGS_NONE, callback, data, nullptr);
    subscriptions_.push_back(id);
    return id;
}

bool PortalSession::create(const RestoreTokenFile& tokens, const ConnectOptions& options, InjectorReport& report) {
    const auto deadline = Clock::now() + portal_setup_timeout;
    // Turns a failed step into the error PortalInjector has always given for it.
    const auto check = [&](const Reply& reply) {
        switch (reply.outcome) {
            case Reply::Outcome::answered:
                if (reply.response == response_success) return true;
                throw InjectionError(Kind::portal_unavailable, "Cannot create a RemoteDesktop session: the portal "
                                                               "answered with code " +
                                                                   std::to_string(reply.response));
            case Reply::Outcome::call_failed:
                throw InjectionError(Kind::portal_unavailable, "Cannot create a RemoteDesktop session: " + reply.error);
            case Reply::Outcome::timed_out:
                throw InjectionError(Kind::portal_unavailable, "The portal did not create a RemoteDesktop session");
            case Reply::Outcome::closed:
                throw session_closed_error();
            case Reply::Outcome::cancelled:
                break;
        }
        return false;
    };

    GVariantBuilder create_options;
    g_variant_builder_init(&create_options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&create_options, "{sv}", "session_handle_token", g_variant_new_string("edgecross"));
    const Reply created = request(
        remote_desktop, "CreateSession", [](GVariant* o) { return g_variant_new("(@a{sv})", o); }, create_options,
        deadline, options.cancelled);
    if (!check(created)) return false;
    const GLibPtr<GVariant> handle(g_variant_lookup_value(created.results.get(), "session_handle", nullptr));
    if (handle == nullptr || (!g_variant_is_of_type(handle.get(), G_VARIANT_TYPE_STRING) &&
                              !g_variant_is_of_type(handle.get(), G_VARIANT_TYPE_OBJECT_PATH))) {
        throw InjectionError(Kind::portal_unavailable, "Cannot create a RemoteDesktop session: no session handle");
    }
    handle_ = g_variant_get_string(handle.get(), nullptr);
    subscribe(
        session_interface, "Closed", handle_.c_str(),
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant*, gpointer self) {
            static_cast<PortalSession*>(self)->closed_ = true;
        },
        this);
    const auto with_session = [this](GVariant* o) { return g_variant_new("(o@a{sv})", handle_.c_str(), o); };

    // The old token is used up by this run, whatever happens.
    const std::optional<std::string> saved_token = tokens.load();
    report.used_saved_token = saved_token.has_value();
    GVariantBuilder devices;
    g_variant_builder_init(&devices, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&devices, "{sv}", "types", g_variant_new_uint32(keyboard_and_pointer));
    g_variant_builder_add(&devices, "{sv}", "persist_mode", g_variant_new_uint32(persist_until_revoked));
    if (saved_token) {
        g_variant_builder_add(&devices, "{sv}", "restore_token", g_variant_new_string(saved_token->c_str()));
    }
    if (!check(request(remote_desktop, "SelectDevices", with_session, devices, deadline, options.cancelled))) {
        return false;
    }

    // Sharing monitors as well (a screen cast with no viewer) may be what makes
    // GNOME offer an absolute pointer with screen regions; --monitors tests it.
    if (options.share_monitors) {
        GVariantBuilder sources;
        g_variant_builder_init(&sources, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&sources, "{sv}", "types", g_variant_new_uint32(monitor_sources));
        g_variant_builder_add(&sources, "{sv}", "multiple", g_variant_new_boolean(TRUE));
        g_variant_builder_add(&sources, "{sv}", "cursor_mode", g_variant_new_uint32(hidden_cursor));
        if (!check(request(screen_cast, "SelectSources", with_session, sources, deadline, options.cancelled))) {
            return false;
        }
    }
    return true;
}

// Portals without a clipboard still give remote control, just no clipboard.
void PortalSession::request_clipboard() {
    clipboard_ = std::make_unique<PortalClipboard>(*this);
    GError* error = nullptr;
    const GLibPtr<GVariant> reply(g_dbus_connection_call_sync(
        connection(), portal::name, portal::path, portal::clipboard, "RequestClipboard",
        g_variant_new("(o@a{sv})", handle_.c_str(), g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
        nullptr, G_DBUS_CALL_FLAGS_NONE, timeout_ms(call_timeout), nullptr, &error));
    if (reply == nullptr) {
        g_clear_error(&error);
        clipboard_.reset();
    }
}

bool PortalSession::start(const RestoreTokenFile& tokens, const ConnectOptions& options, InjectorReport& report) {
    GVariantBuilder start_options;
    g_variant_builder_init(&start_options, G_VARIANT_TYPE_VARDICT);
    const Reply started = request(
        remote_desktop, "Start", [this](GVariant* o) { return g_variant_new("(os@a{sv})", handle_.c_str(), "", o); },
        start_options, Clock::now() + options.permission_timeout, options.cancelled);
    switch (started.outcome) {
        case Reply::Outcome::cancelled:
            return false;
        case Reply::Outcome::timed_out:
            throw InjectionError(Kind::permission_denied,
                                 "Nobody answered the remote control permission prompt within " +
                                     std::to_string(options.permission_timeout.count()) + " seconds");
        case Reply::Outcome::closed:
            throw session_closed_error();
        case Reply::Outcome::call_failed:
            throw InjectionError(Kind::portal_unavailable, "GNOME could not start remote control: " + started.error);
        case Reply::Outcome::answered:
            if (started.response == response_cancelled) {
                throw InjectionError(Kind::permission_denied,
                                     "Remote control was not allowed: the permission prompt was declined");
            }
            if (started.response != response_success) {
                throw InjectionError(Kind::portal_unavailable,
                                     "GNOME could not start remote control: the portal answered with code " +
                                         std::to_string(started.response));
            }
            break;
    }

    // Keep the new restore token so the next run skips the prompt. The old
    // token is used up either way, so without a new one the file is cleared.
    GVariant* results = started.results.get();
    const gchar* token = nullptr;
    g_variant_lookup(results, "restore_token", "&s", &token);
    tokens.save(token != nullptr ? token : "");
    report.token_saved = token != nullptr;
    guint32 granted = 0;
    g_variant_lookup(results, "devices", "u", &granted);
    report.granted_keyboard = (granted & keyboard_device) != 0;
    report.granted_pointer = (granted & pointer_device) != 0;
    gboolean clipboard_enabled = FALSE;
    g_variant_lookup(results, "clipboard_enabled", "b", &clipboard_enabled);
    if (!clipboard_enabled) clipboard_.reset();
    return true;
}

PortalSession::Reply PortalSession::request(const char* interface, const char* method,
                                            const std::function<GVariant*(GVariant*)>& arguments,
                                            GVariantBuilder& options, Clock::time_point deadline,
                                            const std::function<bool()>& cancelled) {
    Reply reply;
    bool answered = false;
    const auto on_response = [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                                GVariant* parameters, gpointer data) {
        auto* state = static_cast<std::pair<Reply*, bool*>*>(data);
        GVariant* results = nullptr;
        g_variant_get(parameters, "(u@a{sv})", &state->first->response, &results);
        state->first->results.reset(results);
        *state->second = true;
    };
    std::pair<Reply*, bool*> state{&reply, &answered};

    // Listen before calling: the answer may come at once.
    const std::string token = "edgecross" + std::to_string(++requests_);
    std::string path = request_prefix_ + token;
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
    guint subscription = subscribe(request_interface, "Response", path.c_str(), on_response, &state);
    const auto unsubscribe = [&] {
        g_dbus_connection_signal_unsubscribe(connection(), subscription);
        std::erase(subscriptions_, subscription);
    };

    GError* error = nullptr;
    const GLibPtr<GVariant> called(g_dbus_connection_call_sync(
        connection(), portal::name, portal::path, interface, method, arguments(vardict(options)), G_VARIANT_TYPE("(o)"),
        G_DBUS_CALL_FLAGS_NONE, timeout_ms(deadline - Clock::now()), nullptr, &error));
    if (called == nullptr) {
        unsubscribe();
        reply.error = take_error_message(error);
        return reply;
    }
    const gchar* actual = nullptr;
    g_variant_get(called.get(), "(&o)", &actual);
    if (path != actual) {  // a portal older than handle_token
        unsubscribe();
        path = actual;
        subscription = subscribe(request_interface, "Response", path.c_str(), on_response, &state);
    }

    while (!answered && !closed_ && !cancelled() && Clock::now() < deadline) {
        dispatch(std::min<std::chrono::milliseconds>(
            std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()), 50ms));
    }
    unsubscribe();
    if (answered) {
        reply.outcome = Reply::Outcome::answered;
        return reply;
    }
    reply.outcome = closed_ ? Reply::Outcome::closed
                  : cancelled() ? Reply::Outcome::cancelled
                                : Reply::Outcome::timed_out;
    // Takes the dialog away, if there is one.
    g_dbus_connection_call(connection(), portal::name, path.c_str(), request_interface, "Close", nullptr, nullptr,
                           G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr);
    return reply;
}

int PortalSession::connect_to_eis() {
    if (closed_) throw session_closed_error();
    GError* error = nullptr;
    GUnixFDList* fds = nullptr;
    const GLibPtr<GVariant> reply(g_dbus_connection_call_with_unix_fd_list_sync(
        connection(), portal::name, portal::path, remote_desktop, "ConnectToEIS",
        g_variant_new("(o@a{sv})", handle_.c_str(), g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
        G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, timeout_ms(call_timeout), nullptr, &fds, nullptr, &error));
    int fd = -1;
    if (reply != nullptr) {
        gint32 index = -1;
        g_variant_get(reply.get(), "(h)", &index);
        fd = fds != nullptr ? g_unix_fd_list_get(fds, index, &error) : -1;
    }
    if (fds != nullptr) g_object_unref(fds);
    if (fd < 0) {
        throw InjectionError(Kind::portal_unavailable,
                             "The portal did not provide an EIS connection: " + take_error_message(error));
    }
    return fd;
}

bool PortalSession::dispatch(std::chrono::milliseconds timeout, int fd) {
    // One round of GLib's main loop by hand, so that `fd` is watched too.
    if (!g_main_context_acquire(context_)) return false;
    gint priority = 0;
    g_main_context_prepare(context_, &priority);
    std::vector<GPollFD> fds(8);
    gint glib_timeout = -1;
    for (;;) {
        const gint needed = g_main_context_query(context_, priority, &glib_timeout, fds.data(),
                                                 static_cast<gint>(fds.size()));
        const bool fits = needed <= static_cast<gint>(fds.size());
        fds.resize(static_cast<std::size_t>(needed));
        if (fits) break;
    }
    const std::size_t glib_fds = fds.size();
    if (fd >= 0) fds.push_back({fd, G_IO_IN, 0});
    auto wait = static_cast<gint>(timeout.count());
    if (glib_timeout >= 0) wait = std::min(wait, glib_timeout);
    g_poll(fds.data(), static_cast<guint>(fds.size()), wait);
    const bool ready = fd >= 0 && fds.back().revents != 0;
    if (g_main_context_check(context_, priority, fds.data(), static_cast<gint>(glib_fds))) {
        g_main_context_dispatch(context_);
    }
    g_main_context_release(context_);
    while (g_main_context_iteration(context_, FALSE)) {  // and whatever that made ready
    }
    return ready;
}

}  // namespace edgecross::platform
