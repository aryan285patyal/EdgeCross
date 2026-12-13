#include "inject_test_command.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "edgecross/core/inject_test.hpp"
#include "exit_codes.hpp"

#ifdef __linux__
#include "edgecross/platform/desktop_info.hpp"
#include "edgecross/platform/portal_injector.hpp"
#include "edgecross/platform/restore_token_file.hpp"
#endif

namespace edgecross::app {

namespace {

struct Options {
    std::optional<double> x;
    std::optional<double> y;
    std::optional<std::string> text;
    int delay_seconds = 5;
    int hold_seconds = 0;
    bool share_monitors = false;
};

// Where to click when GNOME reports no screen regions (relative pointer only).
constexpr double fallback_x = 200;
constexpr double fallback_y = 200;

void print_usage(std::ostream& out) {
    out << "Usage: edgecross-engine --inject-test [options]\n"
           "\n"
           "Asks GNOME for remote control, then moves the pointer, clicks, scrolls and\n"
           "types a test string. Open an empty text editor window first.\n"
           "\n"
           "  --x <px> --y <px>   Where to move and click (default: centre of the first screen)\n"
           "  --text <text>       What to type (US layout, printable ASCII)\n"
           "  --delay <seconds>   Countdown before input starts (default 5)\n"
           "  --hold <seconds>    Keep the session open afterwards, e.g. to test stopping\n"
           "                      sharing from GNOME's top bar (default 0)\n"
           "  --monitors          Also share the monitors, to see whether GNOME then offers\n"
           "                      an absolute pointer\n";
}

double parse_coordinate(std::string_view flag, const char* value) {
    try {
        std::size_t used = 0;
        const double number = std::stod(value, &used);
        if (used == std::string_view(value).size() && std::isfinite(number)) return number;
    } catch (const std::exception&) {
    }
    throw std::invalid_argument(std::string(flag) + " needs a number, got \"" + value + "\"");
}

int parse_seconds(std::string_view flag, const char* value) {
    try {
        std::size_t used = 0;
        const int seconds = std::stoi(value, &used);
        if (used == std::string_view(value).size() && seconds >= 0 && seconds <= 3600) return seconds;
    } catch (const std::exception&) {
    }
    throw std::invalid_argument(std::string(flag) + " needs whole seconds from 0 to 3600, got \"" +
                                value + "\"");
}

Options parse_options(std::span<char* const> args) {
    Options options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view flag = args[i];
        if (flag == "--monitors") {
            options.share_monitors = true;
            continue;
        }
        if (i + 1 >= args.size()) throw std::invalid_argument("unknown or incomplete option: " + std::string(flag));
        const char* value = args[++i];
        if (flag == "--x") {
            options.x = parse_coordinate(flag, value);
        } else if (flag == "--y") {
            options.y = parse_coordinate(flag, value);
        } else if (flag == "--text") {
            options.text = value;
        } else if (flag == "--delay") {
            options.delay_seconds = parse_seconds(flag, value);
        } else if (flag == "--hold") {
            options.hold_seconds = parse_seconds(flag, value);
        } else {
            throw std::invalid_argument("unknown option: " + std::string(flag));
        }
    }
    if (options.x.has_value() != options.y.has_value()) {
        throw std::invalid_argument("--x and --y must be given together");
    }
    if (options.text) (void)core::us_layout_keystrokes(*options.text);  // fail early on bad text
    return options;
}

#ifdef __linux__

using platform::InjectionError;

// The exit code and the next step for the user, for each kind of failure.
struct FailureAdvice {
    int exit_code;
    const char* next_step;
};

FailureAdvice advice_for(InjectionError::Kind kind) {
    switch (kind) {
        case InjectionError::Kind::permission_denied:
            return {exit_code::permission_denied,
                    "Run the command again and choose \"Share\" in GNOME's remote control dialog."};
        case InjectionError::Kind::session_closed:
            return {exit_code::session_closed,
                    "Run the command again to start a new remote control session."};
        case InjectionError::Kind::portal_unavailable:
            return {exit_code::injection_unavailable,
                    "Use a GNOME on Wayland session and check the portal is running:\n"
                    "  systemctl --user status xdg-desktop-portal xdg-desktop-portal-gnome"};
        case InjectionError::Kind::no_devices:
            return {exit_code::injection_unavailable,
                    "GNOME allowed the session but offered no input devices. Please report your\n"
                    "GNOME version (shown above) in the EdgeCross issue tracker."};
    }
    return {exit_code::error, ""};
}

void print_report(const platform::InjectorReport& report) {
    std::cout << "Connected.\n"
              << "  Saved token offered:  " << (report.used_saved_token ? "yes" : "no") << '\n'
              << "  New token saved:      " << (report.token_saved ? "yes" : "no") << '\n'
              << "  Portal granted:       keyboard " << (report.granted_keyboard ? "yes" : "no")
              << ", pointer " << (report.granted_pointer ? "yes" : "no") << '\n'
              << "  Absolute pointer:     " << (report.absolute_pointer ? "yes" : "no") << '\n'
              << "  libei devices:\n";
    for (const auto& device : report.devices) {
        std::cout << "    - \"" << device.name << "\":";
        for (const auto& capability : device.capabilities) std::cout << ' ' << capability;
        std::cout << '\n';
        for (const auto& r : device.regions) {
            std::cout << "        region " << r.width << "x" << r.height << " at (" << r.x << ", "
                      << r.y << "), scale " << r.scale << '\n';
        }
    }
}

// The centre of the first screen region GNOME reported, if any.
std::optional<std::pair<double, double>> first_screen_centre(const platform::InjectorReport& report) {
    for (const auto& device : report.devices) {
        if (!device.regions.empty()) {
            const auto& r = device.regions.front();
            return std::pair{r.x + r.width / 2, r.y + r.height / 2};
        }
    }
    return std::nullopt;
}

int run(const Options& options) {
    using namespace std::chrono;

    const platform::DesktopInfo info = platform::read_desktop_info();
    const platform::RestoreTokenFile tokens(platform::RestoreTokenFile::default_path());
    std::cout << "EdgeCross injection test\n"
              << "  Session:              " << info.session_type << " (" << info.current_desktop << ")\n"
              << "  GNOME Shell:          " << info.gnome_shell_version << '\n'
              << "  RemoteDesktop portal: version " << info.remote_desktop_version
              << ", devices: " << info.remote_desktop_devices << '\n'
              << "  Restore token:        " << tokens.path().string()
              << (tokens.load() ? " (found)" : " (none yet)") << "\n\n"
              << "Asking GNOME for remote control. If a dialog appears, choose \"Share\".\n"
              << std::flush;

    try {
        platform::ConnectOptions connect_options;
        connect_options.share_monitors = options.share_monitors;
        auto injector = platform::PortalInjector::connect(tokens, connect_options);
        const auto& report = injector->report();
        print_report(report);

        core::InjectTestPlan plan;
        if (options.text) plan.text = *options.text;
        if (options.x) {
            plan.x = *options.x;
            plan.y = *options.y;
        } else if (const auto centre = first_screen_centre(report)) {
            plan.x = centre->first;
            plan.y = centre->second;
        } else {
            plan.x = fallback_x;
            plan.y = fallback_y;
            std::cout << "\nGNOME reported no screen regions, so the test clicks at (" << fallback_x
                      << ", " << fallback_y << ").\n";
        }

        std::cout << "\nClick into an empty text editor window now. The pointer will move to ("
                  << plan.x << ", " << plan.y << "), click, scroll, and type:\n  " << plan.text << '\n';
        for (int left = options.delay_seconds; left > 0; --left) {
            std::cout << "  starting in " << left << "...\n" << std::flush;
            injector->process_events_for(seconds(1));
        }

        core::run_inject_test(*injector, plan,
                              [&](milliseconds pause) { injector->process_events_for(pause); });
        injector->process_events_for(milliseconds(200));  // let the last events arrive
        std::cout << "Done.\n";
        if (report.used_relative_fallback) {
            std::cout << "  Note: no absolute pointer, so the position came from relative motion and\n"
                         "  may be off if GNOME applied pointer acceleration.\n";
        }

        if (options.hold_seconds > 0) {
            std::cout << "\nHolding the session for " << options.hold_seconds
                      << " s. To test revoking, stop sharing from GNOME's top bar now.\n" << std::flush;
            injector->process_events_for(seconds(options.hold_seconds));
            std::cout << "Session still active after " << options.hold_seconds << " s.\n";
        }

        if (report.token_saved) {
            std::cout << "\nRestore token saved. Run this again: GNOME should not ask a second time.\n";
        } else {
            std::cout << "\nThe portal returned no restore token, so GNOME will ask again next time.\n";
        }
        return exit_code::ok;
    } catch (const InjectionError& error) {
        const FailureAdvice advice = advice_for(error.kind());
        std::cerr << "\nInput injection is not available: " << error.what() << ".\n"
                  << advice.next_step << '\n';
        return advice.exit_code;
    }
}

#endif  // __linux__

}  // namespace

int inject_test_command(std::span<char* const> args) {
    Options options;
    try {
        if (!args.empty() && std::string_view(args[0]) == "--help") {
            print_usage(std::cout);
            return exit_code::ok;
        }
        options = parse_options(args);
    } catch (const std::invalid_argument& error) {
        std::cerr << "edgecross-engine --inject-test: " << error.what() << "\n\n";
        print_usage(std::cerr);
        return exit_code::usage;
    }

#ifdef __linux__
    try {
        return run(options);
    } catch (const std::exception& error) {
        std::cerr << "edgecross-engine --inject-test: " << error.what() << '\n';
        return exit_code::error;
    }
#else
    std::cerr << "edgecross-engine --inject-test only works on Linux (GNOME on Wayland) for now.\n";
    return exit_code::error;
#endif
}

}  // namespace edgecross::app
