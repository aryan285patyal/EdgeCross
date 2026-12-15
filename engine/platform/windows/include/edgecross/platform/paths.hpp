#pragma once

#include <filesystem>
#include <string>

namespace edgecross::platform {

// The running program.
[[nodiscard]] std::filesystem::path executable_path();

// EdgeCross's folder for the user's settings. It may not exist yet.
[[nodiscard]] std::filesystem::path settings_folder();

// What to call this device until the user names it: its host name.
[[nodiscard]] std::string device_name();

}  // namespace edgecross::platform
