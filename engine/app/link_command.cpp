#include "link_command.hpp"

#include <exception>
#include <iostream>
#include <string_view>

#include "edgecross/ipc/endpoint.hpp"
#include "edgecross/ipc/server.hpp"
#include "exit_codes.hpp"
#include "fake_link.hpp"
#include "local_api.hpp"
#include "real_link.hpp"
#include "stop_request.hpp"

#ifdef __linux__
#include "injection_failure.hpp"
#endif

namespace edgecross::app {

namespace {

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine --link <file> [--fake-input]\n"
           "\n"
           "For development and tests: connects this PC with the one described in the\n"
           "link file, without pairing, and shares the keyboard and mouse of the Windows\n"
           "PC. Push its cursor past a screen edge, or press Ctrl+Alt+F12 there, to switch\n"
           "between the two PCs. docs/link.md explains the file, the monitor layout and\n"
           "how to make certificates.\n"
           "Press Ctrl+C to stop.\n"
           "\n"
           "  --fake-input  For tests: use no real keyboard, mouse or desktop. The PC that\n"
           "                connects reads input from its standard input, and the one that\n"
           "                listens prints what it receives, key presses included. Both\n"
           "                stop when their standard input ends. See docs/testing.md.\n";
}

int run_with_real_input(const core::LinkConfig& config) {
#ifdef _WIN32
    std::cout << "  Ctrl+Alt+F12  control the other PC, or come back\n"
              << (config.layout ? "  Scroll Lock   keep the cursor on the PC it is on\n"
                                : "  There is no \"layout\" in the link file, so screen edges do not switch.\n")
              << "  Ctrl+C        stop (only while controlling this PC)\n"
              << std::endl;
#endif
    StopRequest stop;  // destroyed last: closing the window waits until the cursor is back
    const LocalApi api(ipc::default_endpoint(), stop);
#ifdef __linux__
    try {
        run_link(config, {[&] { return stop.requested(); }, status_printer()});
    } catch (const platform::InjectionError& error) {
        return report_injection_error(error);
    }
#else
    run_link(config, {[&] { return stop.requested(); }, status_printer()});
#endif
    return api.failed() ? exit_code::error : exit_code::ok;
}

}  // namespace

int link_command(std::span<char* const> args) {
    if (args.size() == 1 && std::string_view(args[0]) == "--help") {
        print_usage(std::cout);
        return exit_code::ok;
    }
    const bool fake_input = args.size() == 2 && std::string_view(args[1]) == "--fake-input";
    if (args.size() != 1 && !fake_input) {
        std::cerr << "edgecross-engine --link: needs one link file and takes no option but --fake-input\n\n";
        print_usage(std::cerr);
        return exit_code::usage;
    }
    try {
        const core::LinkConfig config = load_link_config(args[0]);
        int result = exit_code::ok;
        if (fake_input) {
            run_with_fake_input(config);
        } else {
            result = run_with_real_input(config);
        }
        if (result == exit_code::ok) print_line("Stopped.");
        return result;
    } catch (const ipc::AlreadyRunning& error) {
        std::cerr << "edgecross-engine --link: " << error.what() << '\n';
        return exit_code::already_running;
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine --link: " << error.what() << '\n';
        return exit_code::error;
    }
}

}  // namespace edgecross::app
