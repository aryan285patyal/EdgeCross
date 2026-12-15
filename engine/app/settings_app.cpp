#include "settings_app.hpp"

#include <stdexcept>

#include "edgecross/platform/launch.hpp"
#include "edgecross/platform/paths.hpp"

namespace edgecross::app {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr char program_suffix[] = ".exe";
#else
constexpr char program_suffix[] = "";
#endif

}  // namespace

std::optional<ProgramToStart> find_settings_app(const fs::path& engine_folder) {
    const auto program = [](fs::path path) { return path += program_suffix; };
    if (const fs::path installed = program(engine_folder / "ui" / "edgecross-ui"); fs::exists(installed)) {
        return ProgramToStart{installed, {}};
    }
    for (fs::path folder = engine_folder; folder != folder.root_path(); folder = folder.parent_path()) {
        const fs::path source = folder / "ui";
        const fs::path electron = program(source / "node_modules" / "electron" / "dist" / "electron");
        if (fs::exists(source / "out" / "main" / "index.js") && fs::exists(electron)) {
            return ProgramToStart{electron, {source}};
        }
    }
    return std::nullopt;
}

void open_settings_app(SettingsPage page) {
    auto app = find_settings_app(platform::executable_path().parent_path());
    if (!app) throw std::runtime_error("the settings app is not installed");
    // ui/src/main/index.ts reads them.
    if (page == SettingsPage::problem) app->arguments.emplace_back("--problem");
    if (page == SettingsPage::layout) app->arguments.emplace_back("--layout");
    platform::launch(app->program, app->arguments);
}

}  // namespace edgecross::app
