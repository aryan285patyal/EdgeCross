#pragma once

#include <filesystem>

namespace edgecross::platform {

// The running program.
[[nodiscard]] std::filesystem::path executable_path();

// EdgeCross's folder for the user's settings. It may not exist yet.
[[nodiscard]] std::filesystem::path settings_folder();

}  // namespace edgecross::platform
