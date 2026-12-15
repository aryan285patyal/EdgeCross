#include "autostart_command.hpp"

#include <exception>
#include <iostream>
#include <string_view>

#include "edgecross/platform/autostart.hpp"
#include "edgecross/platform/paths.hpp"
#include "exit_codes.hpp"

namespace edgecross::app {

int autostart_command(std::span<char* const> args) {
    const std::string_view choice = args.size() == 1 ? args[0] : "";
    if (choice != "on" && choice != "off" && choice != "status") {
        std::cerr << "Usage: edgecross-engine --autostart on|off|status\n"
                     "\n"
                     "Starts this program in the background whenever you sign in, or not.\n";
        return exit_code::usage;
    }
    try {
        const platform::Autostart autostart;
        if (choice == "on") autostart.enable(platform::executable_path());
        if (choice == "off") autostart.disable();
        std::cout << "Autostart is " << (autostart.enabled() ? "on" : "off") << ".\n";
        return exit_code::ok;
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine --autostart: " << error.what() << '\n';
        return exit_code::error;
    }
}

}  // namespace edgecross::app
