// The portal's clipboard. What another program copied is read with
// SelectionRead; what write() puts on the clipboard stays here and is handed
// over through SelectionWrite each time the portal sends SelectionTransfer
// (someone pastes). Every transfer goes through a pipe.
#include <fcntl.h>
#include <gio/gunixfdlist.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include "portal_session.hpp"

namespace edgecross::platform {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// Waiting longer for another program would hold up the keyboard and mouse.
constexpr auto read_timeout = 1s;
constexpr auto write_timeout = 2s;
constexpr int call_timeout_ms = 1000;

// Password managers such as KeePassXC add this type, with "secret", to what they copy.
constexpr std::string_view password_hint = "x-kde-passwordManagerHint";

// Read in this order. GTK and Qt programs offer the first, X11 programs the others.
constexpr std::array<std::string_view, 3> readable_text_types{core::text_mime_type, "UTF8_STRING", "text/plain"};
// Offered for text, so that every kind of program can paste it.
constexpr std::array<std::string_view, 5> text_types{core::text_mime_type, "text/plain", "UTF8_STRING", "STRING",
                                                     "TEXT"};

std::chrono::milliseconds time_left(Clock::time_point deadline) {
    return std::max(0ms, std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()));
}

// Whether `fd` became ready for `events` before the deadline.
bool wait_for(int fd, short events, Clock::time_point deadline) {
    pollfd ready{fd, events, 0};
    int result = 0;
    do {
        result = ::poll(&ready, 1, static_cast<int>(time_left(deadline).count()));
    } while (result < 0 && errno == EINTR);
    return result > 0;
}

void make_nonblocking(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK); }

// Reads `fd` to its end, or nullopt at the deadline. Stops once there is more
// than `limit`.
std::optional<std::string> read_all(int fd, std::size_t limit, Clock::time_point deadline) {
    std::string data;
    std::array<char, 64 * 1024> chunk{};
    for (;;) {
        const ssize_t got = ::read(fd, chunk.data(), chunk.size());
        if (got > 0) {
            data.append(chunk.data(), static_cast<std::size_t>(got));
            if (data.size() > limit) return data;
        } else if (got == 0) {
            return data;
        } else if (errno == EAGAIN) {
            if (!wait_for(fd, POLLIN, deadline)) return std::nullopt;
        } else if (errno != EINTR) {
            return std::nullopt;
        }
    }
}

// Writes all of `data` to `fd` before the deadline. A reader that gives up
// early must not end the engine with SIGPIPE, so the signal is blocked here
// and taken off the thread again.
bool write_all(int fd, std::string_view data, Clock::time_point deadline) {
    sigset_t pipe_signal;
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    sigset_t old_mask;
    pthread_sigmask(SIG_BLOCK, &pipe_signal, &old_mask);
    bool broken = false;
    while (!data.empty()) {
        const ssize_t written = ::write(fd, data.data(), data.size());
        if (written >= 0) {
            data.remove_prefix(static_cast<std::size_t>(written));
        } else if (errno == EAGAIN) {
            if (!wait_for(fd, POLLOUT, deadline)) break;
        } else if (errno != EINTR) {
            broken = errno == EPIPE;
            break;
        }
    }
    if (broken) {
        const timespec now{};
        while (sigtimedwait(&pipe_signal, nullptr, &now) < 0 && errno == EINTR) {
        }
    }
    pthread_sigmask(SIG_SETMASK, &old_mask, nullptr);
    return data.empty();
}

// The fd that a portal method returned as its only value, or -1.
int returned_fd(GVariant* reply, GUnixFDList* fds) {
    if (reply == nullptr || fds == nullptr) return -1;
    gint32 index = -1;
    g_variant_get(reply, "(h)", &index);
    return g_unix_fd_list_get(fds, index, nullptr);
}

// The portal says "mime_types" and "session_is_owner". Mutter, behind it, says
// "mime-types" (inside a tuple) and "session-is-owner"; both are understood.
GLibPtr<GVariant> lookup(GVariant* options, const char* name, const char* mutter_name) {
    GVariant* value = g_variant_lookup_value(options, name, nullptr);
    return GLibPtr<GVariant>(value != nullptr ? value : g_variant_lookup_value(options, mutter_name, nullptr));
}

bool is_text_type(std::string_view mime_type) { return std::ranges::find(text_types, mime_type) != text_types.end(); }

std::string_view trim_end(std::string_view text) {
    while (!text.empty() && (text.back() == '\0' || text.back() == '\n' || text.back() == ' ')) text.remove_suffix(1);
    return text;
}

}  // namespace

PortalClipboard::PortalClipboard(PortalSession& session) : session_(session) {
    for (const auto& [signal, callback] : {std::pair{"SelectionOwnerChanged", &on_owner_changed},
                                           std::pair{"SelectionTransfer", &on_transfer}}) {
        subscriptions_.push_back(g_dbus_connection_signal_subscribe(session.connection(), portal::name,
                                                                    portal::clipboard, signal, portal::path, nullptr,
                                                                    G_DBUS_SIGNAL_FLAGS_NONE, callback, this, nullptr));
    }
}

PortalClipboard::~PortalClipboard() {
    for (const guint subscription : subscriptions_) {
        g_dbus_connection_signal_unsubscribe(session_.connection(), subscription);
    }
}

std::uint64_t PortalClipboard::change_count() {
    session_.dispatch(0ms);
    return changes_;
}

core::ClipboardSnapshot PortalClipboard::read() {
    core::ClipboardSnapshot snapshot;
    session_.dispatch(0ms);
    if (session_.closed()) return snapshot;
    if (session_owns_) {  // the portal does not read the session's own selection back
        snapshot.content = written_;
        return snapshot;
    }
    const auto deadline = Clock::now() + read_timeout;
    if (offered(password_hint)) {
        // Unreadable counts as secret: better not shared than leaked.
        const auto hint = read_type(password_hint, 64, deadline);
        if (!hint || trim_end(*hint) == "secret") {
            snapshot.sensitive = true;
            return snapshot;
        }
    }

    std::size_t room = core::max_clipboard_bytes;
    // Adds the clipboard's `mime_type` as `shared_type`. False if it is too big.
    const auto add = [&](std::string_view mime_type, std::string_view shared_type) {
        std::optional<std::string> data = read_type(mime_type, room, deadline);
        if (!data) return true;
        if (data->size() > room) return false;
        if (shared_type == core::text_mime_type) {
            while (!data->empty() && data->back() == '\0') data->pop_back();
        }
        if (!data->empty()) {
            room -= data->size();
            snapshot.content.items.push_back({std::string(shared_type), std::move(*data)});
        }
        return true;
    };
    bool fits = true;
    if (const auto text = std::ranges::find_if(readable_text_types, [&](auto type) { return offered(type); });
        text != readable_text_types.end()) {
        fits = add(*text, core::text_mime_type);
    }
    if (fits && offered(core::png_mime_type)) fits = add(core::png_mime_type, core::png_mime_type);
    if (!fits) {
        snapshot.content = {};
        snapshot.too_big = true;
    }
    return snapshot;
}

void PortalClipboard::write(const core::ClipboardContent& content) {
    try {
        session_.dispatch(0ms);  // earlier owner changes first, so they are not taken for later ones
        if (content.empty() || session_.closed()) return;
        GVariantBuilder types;
        g_variant_builder_init(&types, G_VARIANT_TYPE_STRING_ARRAY);
        bool any = false;
        for (const core::ClipboardItem& item : content.items) {
            if (item.mime_type == core::text_mime_type) {
                for (const std::string_view type : text_types) g_variant_builder_add(&types, "s", type.data());
                any = true;
            } else if (item.mime_type == core::png_mime_type) {
                g_variant_builder_add(&types, "s", core::png_mime_type.data());
                any = true;
            }
        }
        if (!any) {
            g_variant_builder_clear(&types);
            return;
        }
        GVariantBuilder options;
        g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
        g_variant_builder_add(&options, "{sv}", "mime_types", g_variant_builder_end(&types));
        GError* error = nullptr;
        const GLibPtr<GVariant> reply(g_dbus_connection_call_sync(
            session_.connection(), portal::name, portal::path, portal::clipboard, "SetSelection",
            g_variant_new("(oa{sv})", session_.handle().c_str(), &options), nullptr, G_DBUS_CALL_FLAGS_NONE,
            call_timeout_ms, nullptr, &error));
        if (reply == nullptr) {  // the clipboard keeps what it had
            g_clear_error(&error);
            return;
        }
        written_ = content;
        session_owns_ = true;
    } catch (...) {  // out of memory: the clipboard keeps what it had
    }
}

bool PortalClipboard::offered(std::string_view mime_type) const {
    return std::ranges::find(offered_, mime_type) != offered_.end();
}

std::optional<std::string> PortalClipboard::read_type(std::string_view mime_type, std::size_t limit,
                                                      Clock::time_point deadline) {
    GError* error = nullptr;
    GUnixFDList* fds = nullptr;
    const GLibPtr<GVariant> reply(g_dbus_connection_call_with_unix_fd_list_sync(
        session_.connection(), portal::name, portal::path, portal::clipboard, "SelectionRead",
        g_variant_new("(os)", session_.handle().c_str(), std::string(mime_type).c_str()), G_VARIANT_TYPE("(h)"),
        G_DBUS_CALL_FLAGS_NONE, static_cast<int>(std::max(1ms, time_left(deadline)).count()), nullptr, &fds, nullptr,
        &error));
    g_clear_error(&error);
    const int fd = returned_fd(reply.get(), fds);
    if (fds != nullptr) g_object_unref(fds);
    if (fd < 0) return std::nullopt;
    make_nonblocking(fd);
    std::optional<std::string> data = read_all(fd, limit, deadline);
    ::close(fd);
    return data;
}

void PortalClipboard::transfer(std::string_view mime_type, guint32 serial) {
    const std::string_view shared_type = is_text_type(mime_type) ? core::text_mime_type : mime_type;
    const auto item = std::ranges::find(written_.items, shared_type, &core::ClipboardItem::mime_type);
    std::optional<std::string> data;
    if (item != written_.items.end()) data = item->data;
    // On a thread of its own: a large paste must not hold up the input that
    // this thread injects. GDBus connections may be used from any thread.
    std::thread([connection = GLibPtr<GDBusConnection>(G_DBUS_CONNECTION(g_object_ref(session_.connection()))),
                 handle = session_.handle(), serial, data = std::move(data)] {
        bool done = false;
        if (data) {
            GError* error = nullptr;
            GUnixFDList* fds = nullptr;
            const GLibPtr<GVariant> reply(g_dbus_connection_call_with_unix_fd_list_sync(
                connection.get(), portal::name, portal::path, portal::clipboard, "SelectionWrite",
                g_variant_new("(ou)", handle.c_str(), serial), G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE,
                call_timeout_ms, nullptr, &fds, nullptr, &error));
            g_clear_error(&error);
            const int fd = returned_fd(reply.get(), fds);
            if (fds != nullptr) g_object_unref(fds);
            if (fd >= 0) {
                make_nonblocking(fd);
                done = write_all(fd, *data, Clock::now() + write_timeout);
                ::close(fd);
            }
        }
        g_dbus_connection_call(connection.get(), portal::name, portal::path, portal::clipboard, "SelectionWriteDone",
                               g_variant_new("(oub)", handle.c_str(), serial, done), nullptr, G_DBUS_CALL_FLAGS_NONE,
                               -1, nullptr, nullptr, nullptr);
        g_dbus_connection_flush_sync(connection.get(), nullptr, nullptr);
    }).detach();
}

void PortalClipboard::on_owner_changed(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                                       GVariant* arguments, gpointer data) {
    auto* self = static_cast<PortalClipboard*>(data);
    if (!g_variant_is_of_type(arguments, G_VARIANT_TYPE("(oa{sv})"))) return;
    const gchar* handle = nullptr;
    GVariant* options_value = nullptr;
    g_variant_get(arguments, "(&o@a{sv})", &handle, &options_value);
    const GLibPtr<GVariant> options(options_value);
    if (self->session_.handle() != handle) return;

    const GLibPtr<GVariant> owner = lookup(options.get(), "session_is_owner", "session-is-owner");
    if (owner != nullptr && g_variant_is_of_type(owner.get(), G_VARIANT_TYPE_BOOLEAN) &&
        g_variant_get_boolean(owner.get())) {
        self->session_owns_ = true;  // write() did this: not a change
        return;
    }
    self->session_owns_ = false;
    self->offered_.clear();
    GLibPtr<GVariant> types = lookup(options.get(), "mime_types", "mime-types");
    if (types != nullptr && g_variant_is_of_type(types.get(), G_VARIANT_TYPE("(as)"))) {
        types.reset(g_variant_get_child_value(types.get(), 0));
    }
    if (types != nullptr && g_variant_is_of_type(types.get(), G_VARIANT_TYPE_STRING_ARRAY)) {
        GVariantIter iter;
        g_variant_iter_init(&iter, types.get());
        const gchar* type = nullptr;
        while (g_variant_iter_next(&iter, "&s", &type)) self->offered_.emplace_back(type);
    }
    ++self->changes_;
}

void PortalClipboard::on_transfer(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
                                  GVariant* arguments, gpointer data) {
    auto* self = static_cast<PortalClipboard*>(data);
    if (!g_variant_is_of_type(arguments, G_VARIANT_TYPE("(osu)"))) return;
    const gchar* handle = nullptr;
    const gchar* mime_type = nullptr;
    guint32 serial = 0;
    g_variant_get(arguments, "(&o&su)", &handle, &mime_type, &serial);
    if (self->session_.handle() == handle) self->transfer(mime_type, serial);
}

}  // namespace edgecross::platform
