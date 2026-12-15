#pragma once

#include <filesystem>
#include <string>

namespace edgecross::app {

struct BackgroundOptions {
    std::string endpoint;
    std::filesystem::path settings_folder;  // does not have to exist yet
    bool api_only = false;            // for tests: no tray icon and no link
};

// The background program: serves the local API, shows the tray icon, pairs
// and runs the link with the paired devices, until it is stopped or the user
// quits. Returns
// an exit code. Throws ipc::AlreadyRunning if there is another one.
int run_background_engine(const BackgroundOptions& options);

}  // namespace edgecross::app
