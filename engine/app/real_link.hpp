#pragma once

#include <exception>
#include <filesystem>
#include <string>

#include "edgecross/core/link_config.hpp"
#include "link_runner.hpp"

namespace edgecross::app {

// Throws std::runtime_error with a message that names the file.
[[nodiscard]] core::LinkConfig load_link_config(const std::filesystem::path& path);

// Runs the link with the real keyboard, mouse and desktop of this PC until a
// stop is requested. Windows sends, Linux receives. Throws if it cannot go on;
// on Linux, platform::InjectionError says why input injection does not work.
void run_link(const core::LinkConfig& config, const LinkHost& host);

// Why run_link() could not go on, for the tray.
struct LinkProblem {
    std::string text;
    bool temporary = false;  // trying again later may help
};
[[nodiscard]] LinkProblem describe_link_failure(const std::exception& error);

}  // namespace edgecross::app
