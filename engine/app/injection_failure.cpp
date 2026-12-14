#include "injection_failure.hpp"

#include <iostream>

#include "exit_codes.hpp"

namespace edgecross::app {

namespace {

using platform::InjectionError;

// What to tell the user about each kind of failure.
struct FailureAdvice {
    int exit_code;
    const char* next_step;
    const char* summary;
};

FailureAdvice advice_for(InjectionError::Kind kind) {
    switch (kind) {
        case InjectionError::Kind::permission_denied:
            return {exit_code::permission_denied,
                    "Run the command again and choose \"Share\" in GNOME's remote control dialog.",
                    "Remote control was not allowed"};
        case InjectionError::Kind::session_closed:
            return {exit_code::session_closed,
                    "Run the command again to start a new remote control session.",
                    "Remote control was stopped in GNOME"};
        case InjectionError::Kind::portal_unavailable:
            return {exit_code::injection_unavailable,
                    "Use a GNOME on Wayland session and check the portal is running:\n"
                    "  systemctl --user status xdg-desktop-portal xdg-desktop-portal-gnome",
                    "Remote control is not available"};
        case InjectionError::Kind::no_devices:
            return {exit_code::injection_unavailable,
                    "GNOME allowed the session but offered no input devices. Please report your\n"
                    "GNOME version (shown above) in the EdgeCross issue tracker.",
                    "Remote control is not available"};
    }
    return {exit_code::error, "", ""};
}

}  // namespace

int report_injection_error(const InjectionError& error) {
    const FailureAdvice advice = advice_for(error.kind());
    std::cerr << "\nInput injection is not available: " << error.what() << ".\n" << advice.next_step << '\n';
    return advice.exit_code;
}

std::string injection_problem(const InjectionError& error) { return advice_for(error.kind()).summary; }

}  // namespace edgecross::app
