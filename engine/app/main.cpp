// edgecross-engine: the background program. Without arguments it shares the
// keyboard and mouse, shows the tray icon and serves the local API the UI
// talks to.
#include <exception>
#include <iostream>
#include <span>
#include <string_view>

#include "autostart_command.hpp"
#include "background_engine.hpp"
#include "capture_test_command.hpp"
#include "edgecross/ipc/endpoint.hpp"
#include "edgecross/ipc/server.hpp"
#include "edgecross/platform/paths.hpp"
#include "edgecross/version.hpp"
#include "exit_codes.hpp"
#include "inject_test_command.hpp"
#include "link_command.hpp"

namespace {

namespace app = edgecross::app;
namespace exit_code = edgecross::app::exit_code;

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine [--endpoint <path>] [--api-only]\n"
           "       edgecross-engine --autostart on|off|status\n"
           "       edgecross-engine --link <file>             (see --link --help)\n"
           "       edgecross-engine --inject-test [options]   (Linux; see --inject-test --help)\n"
           "       edgecross-engine --capture-test [options]  (Windows; see --capture-test --help)\n"
           "       edgecross-engine --version | --help\n"
           "\n"
           "Runs in the background with a tray icon and shares the keyboard and mouse with\n"
           "the paired PCs. docs/background-engine.md and docs/pairing.md explain it.\n"
           "\n"
           "  --endpoint <path>  Listen for the settings app on this pipe/socket instead of\n"
           "                     the default\n"
           "                     (" << edgecross::ipc::default_endpoint() << ")\n"
           "  --api-only         For tests: only talk to the settings app; no tray icon, no\n"
           "                     link\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2) {
        const std::string_view command = argv[1];
        const std::span<char* const> options(argv + 2, static_cast<std::size_t>(argc - 2));
        if (command == "--link") return app::link_command(options);
        if (command == "--autostart") return app::autostart_command(options);
        if (command == "--capture-test") return app::capture_test_command(options);
        if (command == "--inject-test") return app::inject_test_command(options);
    }

    app::BackgroundOptions options;
    options.endpoint = edgecross::ipc::default_endpoint();
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version") {
            std::cout << "edgecross-engine " << EDGECROSS_VERSION << '\n';
            return exit_code::ok;
        }
        if (arg == "--help") {
            print_usage(std::cout);
            return exit_code::ok;
        }
        if (arg == "--endpoint" && i + 1 < argc) {
            options.endpoint = argv[++i];
        } else if (arg == "--api-only") {
            options.api_only = true;
        } else {
            std::cerr << "edgecross-engine: unknown argument: " << arg << "\n\n";
            print_usage(std::cerr);
            return exit_code::usage;
        }
    }

    try {
        if (!options.api_only) options.settings_folder = edgecross::platform::settings_folder();
        return app::run_background_engine(options);
    } catch (const edgecross::ipc::AlreadyRunning& error) {
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
        return exit_code::already_running;
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine: " << error.what() << std::endl;
        return exit_code::error;
    }
}
