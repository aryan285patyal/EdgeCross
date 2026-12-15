#pragma once

#include <filesystem>
#include <optional>
#include <vector>

namespace edgecross::app {

struct ProgramToStart {
    std::filesystem::path program;
    std::vector<std::filesystem::path> arguments;
};

// Finds EdgeCross's settings app for the engine in `engine_folder`: installed
// as ui/edgecross-ui next to it, or built in the source folder around it.
[[nodiscard]] std::optional<ProgramToStart> find_settings_app(const std::filesystem::path& engine_folder);

// Opens the settings app, or brings it to the front; with `show_problem`, the
// window that explains the current problem (docs/problems.md). Throws
// std::runtime_error if it is missing or cannot be started.
void open_settings_app(bool show_problem = false);

}  // namespace edgecross::app
