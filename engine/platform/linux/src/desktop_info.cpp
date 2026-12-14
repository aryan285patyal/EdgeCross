#include "edgecross/platform/desktop_info.hpp"

#include <gio/gio.h>

#include <cstdlib>

#include "glib_helpers.hpp"

namespace edgecross::platform {

namespace {

std::string env_or_unknown(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0' ? value : "unknown";
}

// Reads a D-Bus property from the session bus, or returns nullptr.
GVariant* read_property(GDBusConnection* bus, const char* service, const char* object,
                        const char* interface, const char* property) {
    GVariant* reply = g_dbus_connection_call_sync(
        bus, service, object, "org.freedesktop.DBus.Properties", "Get",
        g_variant_new("(ss)", interface, property), G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr);
    if (reply == nullptr) return nullptr;
    GVariant* value = nullptr;
    g_variant_get(reply, "(v)", &value);
    g_variant_unref(reply);
    return value;
}

}  // namespace

DesktopInfo read_desktop_info() {
    DesktopInfo info{env_or_unknown("XDG_SESSION_TYPE"), env_or_unknown("XDG_CURRENT_DESKTOP"),
                     "unknown", "unknown", "unknown"};

    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (bus == nullptr) return info;

    if (GVariant* v = read_property(bus, "org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell",
                                    "ShellVersion")) {
        if (g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) {
            info.gnome_shell_version = g_variant_get_string(v, nullptr);
        }
        g_variant_unref(v);
    }

    constexpr const char* portal = "org.freedesktop.portal.Desktop";
    constexpr const char* portal_path = "/org/freedesktop/portal/desktop";
    constexpr const char* remote = "org.freedesktop.portal.RemoteDesktop";
    if (GVariant* v = read_property(bus, portal, portal_path, remote, "version")) {
        if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT32)) {
            info.remote_desktop_version = std::to_string(g_variant_get_uint32(v));
        }
        g_variant_unref(v);
    }
    if (GVariant* v = read_property(bus, portal, portal_path, remote, "AvailableDeviceTypes")) {
        if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT32)) {
            const guint32 types = g_variant_get_uint32(v);
            std::string names;
            auto add = [&](guint32 bit, const char* name) {
                if ((types & bit) == 0) return;
                if (!names.empty()) names += ", ";
                names += name;
            };
            add(1, "keyboard");
            add(2, "pointer");
            add(4, "touchscreen");
            info.remote_desktop_devices = names.empty() ? "none" : names;
        }
        g_variant_unref(v);
    }

    g_object_unref(bus);
    return info;
}

bool screen_locked() {
    const GLibPtr<GDBusConnection> bus(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr));
    if (bus == nullptr) return false;
    const GLibPtr<GVariant> reply(g_dbus_connection_call_sync(
        bus.get(), "org.gnome.ScreenSaver", "/org/gnome/ScreenSaver", "org.gnome.ScreenSaver", "GetActive", nullptr,
        G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, nullptr, nullptr));
    gboolean active = FALSE;
    if (reply != nullptr) g_variant_get(reply.get(), "(b)", &active);
    return active != FALSE;
}

}  // namespace edgecross::platform
