#include "edgecross/platform/autostart.hpp"

#include <stdexcept>
#include <string>

#include "glib_helpers.hpp"

namespace edgecross::platform {

namespace {

namespace fs = std::filesystem;

constexpr char group[] = G_KEY_FILE_DESKTOP_GROUP;

// One quoted argument of a desktop file's Exec line.
std::string quoted(const std::string& argument) {
    std::string result = "\"";
    for (const char c : argument) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') result += '\\';
        if (c == '%') result += '%';
        result += c;
    }
    return result + '"';
}

}  // namespace

Autostart::Autostart() : Autostart(fs::path(g_get_user_config_dir()) / "autostart") {}
Autostart::Autostart(const fs::path& folder) : file_(folder / "edgecross-engine.desktop") {}

void Autostart::enable(const fs::path& program) const {
    const GLibPtr<GKeyFile> file(g_key_file_new());
    const auto set = [&](const char* key, const std::string& value) {
        g_key_file_set_string(file.get(), group, key, value.c_str());
    };
    set(G_KEY_FILE_DESKTOP_KEY_TYPE, G_KEY_FILE_DESKTOP_TYPE_APPLICATION);
    set(G_KEY_FILE_DESKTOP_KEY_NAME, "EdgeCross");
    set(G_KEY_FILE_DESKTOP_KEY_COMMENT, "Shares the keyboard and mouse between your PCs");
    set(G_KEY_FILE_DESKTOP_KEY_EXEC, quoted(program.string()));
    g_key_file_set_boolean(file.get(), group, G_KEY_FILE_DESKTOP_KEY_NO_DISPLAY, TRUE);

    fs::create_directories(file_.parent_path());
    GError* error = nullptr;
    if (!g_key_file_save_to_file(file.get(), file_.c_str(), &error)) {
        throw std::runtime_error("cannot turn autostart on: " + take_error_message(error));
    }
}

void Autostart::disable() const { fs::remove(file_); }

bool Autostart::enabled() const {
    const GLibPtr<GKeyFile> file(g_key_file_new());
    if (!g_key_file_load_from_file(file.get(), file_.c_str(), G_KEY_FILE_NONE, nullptr)) return false;
    // Desktops use these to switch an entry off without deleting it.
    constexpr char gnome_key[] = "X-GNOME-Autostart-enabled";
    const bool hidden = g_key_file_get_boolean(file.get(), group, G_KEY_FILE_DESKTOP_KEY_HIDDEN, nullptr);
    const bool off_in_gnome = g_key_file_has_key(file.get(), group, gnome_key, nullptr) &&
                              !g_key_file_get_boolean(file.get(), group, gnome_key, nullptr);
    return !hidden && !off_in_gnome;
}

}  // namespace edgecross::platform
