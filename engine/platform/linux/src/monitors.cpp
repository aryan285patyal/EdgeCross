#include "edgecross/platform/monitors.hpp"

#include <gio/gio.h>

#include <cmath>
#include <string_view>
#include <utility>

#include "display_config.hpp"

namespace edgecross::platform {

namespace {

// Desktop pixels already include the display scale.
constexpr double logical_pixels_per_inch = 96;

// The size in pixels that the screen called `connector` currently shows, or 0 x 0.
core::Size current_mode(GVariant* screens, std::string_view connector) {
    core::Size size;
    GVariantIter screen_iter;
    g_variant_iter_init(&screen_iter, screens);
    const char* name = nullptr;
    GVariant* modes = nullptr;
    while (g_variant_iter_next(&screen_iter, "((&ssss)@a(siiddada{sv})a{sv})", &name, nullptr, nullptr, nullptr,
                               &modes, nullptr)) {
        if (name == connector) {
            GVariantIter mode_iter;
            g_variant_iter_init(&mode_iter, modes);
            gint32 width = 0;
            gint32 height = 0;
            GVariant* properties = nullptr;
            while (g_variant_iter_next(&mode_iter, "(siiddad@a{sv})", nullptr, &width, &height, nullptr, nullptr,
                                       nullptr, &properties)) {
                gboolean is_current = FALSE;
                g_variant_lookup(properties, "is-current", "b", &is_current);
                if (is_current) size = {static_cast<double>(width), static_cast<double>(height)};
                g_variant_unref(properties);
            }
        }
        g_variant_unref(modes);
    }
    return size;
}

// The size that the screen called `connector` reports, or 0 x 0.
core::Size reported_size(GVariant* resources, std::string_view connector) {
    if (resources == nullptr) return {};
    core::Size size;
    GVariant* outputs = g_variant_get_child_value(resources, 2);
    GVariantIter iter;
    g_variant_iter_init(&iter, outputs);
    const char* name = nullptr;
    GVariant* properties = nullptr;
    while (g_variant_iter_next(&iter, "(uxiau&sauau@a{sv})", nullptr, nullptr, nullptr, nullptr, &name, nullptr,
                               nullptr, &properties)) {
        gint32 width = 0;
        gint32 height = 0;
        if (name == connector && g_variant_lookup(properties, "width-mm", "i", &width) &&
            g_variant_lookup(properties, "height-mm", "i", &height)) {
            size = {static_cast<double>(width), static_cast<double>(height)};
        }
        g_variant_unref(properties);
    }
    g_variant_unref(outputs);
    return size;
}

// Calls a method without arguments. Returns nullptr if GNOME does not answer.
GVariant* ask_display_config(GDBusConnection* bus, const char* method, const char* reply_type) {
    return g_dbus_connection_call_sync(bus, "org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig",
                                       "org.gnome.Mutter.DisplayConfig", method, nullptr,
                                       G_VARIANT_TYPE(reply_type), G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr);
}

}  // namespace

std::vector<core::Monitor> monitors_from_display_config(GVariant* state, GVariant* resources) {
    std::vector<core::Monitor> monitors;
    GVariant* screens = g_variant_get_child_value(state, 1);
    GVariant* logical_monitors = g_variant_get_child_value(state, 2);
    GVariant* properties = g_variant_get_child_value(state, 3);
    constexpr guint32 physical_layout = 2;  // then GNOME does not divide sizes by the scale
    guint32 layout_mode = 0;
    g_variant_lookup(properties, "layout-mode", "u", &layout_mode);

    GVariantIter iter;
    g_variant_iter_init(&iter, logical_monitors);
    gint32 x = 0;
    gint32 y = 0;
    double scale = 1;
    guint32 transform = 0;
    GVariant* shown_on = nullptr;
    while (g_variant_iter_next(&iter, "(iidub@a(ssss)a{sv})", &x, &y, &scale, &transform, nullptr, &shown_on,
                               nullptr)) {
        // A mirrored part of the desktop is on several screens; the first one stands for all.
        if (g_variant_n_children(shown_on) > 0) {
            const char* connector = nullptr;
            g_variant_get_child(shown_on, 0, "(&ssss)", &connector, nullptr, nullptr, nullptr);
            core::Size pixels = current_mode(screens, connector);
            if (transform % 2 == 1) std::swap(pixels.width, pixels.height);  // turned by 90 or 270 degrees
            if (layout_mode != physical_layout && scale > 0) {
                pixels = {std::round(pixels.width / scale), std::round(pixels.height / scale)};
            }
            if (pixels.width > 0 && pixels.height > 0) {
                monitors.push_back({connector,
                                    {static_cast<double>(x), static_cast<double>(y)},
                                    pixels,
                                    core::physical_size(pixels, reported_size(resources, connector),
                                                        logical_pixels_per_inch)});
            }
        }
        g_variant_unref(shown_on);
    }
    g_variant_unref(properties);
    g_variant_unref(logical_monitors);
    g_variant_unref(screens);
    return monitors;
}

std::vector<core::Monitor> read_monitors() {
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (bus == nullptr) return {};
    std::vector<core::Monitor> monitors;
    if (GVariant* state = ask_display_config(bus, "GetCurrentState", display_state_type)) {
        GVariant* resources = ask_display_config(bus, "GetResources", display_resources_type);
        monitors = monitors_from_display_config(state, resources);
        if (resources != nullptr) g_variant_unref(resources);
        g_variant_unref(state);
    }
    g_object_unref(bus);
    return monitors;
}

}  // namespace edgecross::platform
