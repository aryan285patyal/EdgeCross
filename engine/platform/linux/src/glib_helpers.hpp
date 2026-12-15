#pragma once

#include <gio/gio.h>

#include <memory>
#include <string>

namespace edgecross::platform {

// Releases what GLib functions return.
struct GLibDeleter {
    void operator()(GDBusConnection* connection) const { g_object_unref(connection); }
    void operator()(GDBusNodeInfo* info) const { g_dbus_node_info_unref(info); }
    void operator()(GKeyFile* file) const { g_key_file_unref(file); }
    void operator()(GVariant* value) const { g_variant_unref(value); }
    void operator()(gchar* text) const { g_free(text); }
};

template <class T>
using GLibPtr = std::unique_ptr<T, GLibDeleter>;

// The error's text. Frees the error and clears the pointer.
inline std::string take_error_message(GError*& error) {
    std::string message = error != nullptr ? error->message : "unknown error";
    g_clear_error(&error);
    return message;
}

}  // namespace edgecross::platform
