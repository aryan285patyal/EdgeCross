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

enum class SettingsPage {
    main,     // the screen it was on
    problem,  // the window that explains the current problem (docs/problems.md)
    layout,   // the Layout screen (docs/layout.md)
};

// Opens the settings app on `page`, or brings it to the front. Throws
// std::runtime_error if it is missing or cannot be started.
void open_settings_app(SettingsPage page = SettingsPage::main);

}  // namespace edgecross::app
