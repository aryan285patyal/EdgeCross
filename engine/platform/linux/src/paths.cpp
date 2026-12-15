#include "edgecross/platform/paths.hpp"

#include <glib.h>

namespace edgecross::platform {

std::filesystem::path executable_path() { return std::filesystem::read_symlink("/proc/self/exe"); }

// $XDG_CONFIG_HOME, falling back to ~/.config.
std::filesystem::path settings_folder() { return std::filesystem::path(g_get_user_config_dir()) / "edgecross"; }

std::string device_name() { return g_get_host_name(); }

}  // namespace edgecross::platform
