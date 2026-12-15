#pragma once

#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

// Problems the user must know about, with the next step to fix them (issue #9,
// design decisions D17 and D24). docs/problems.md lists them for people.
namespace edgecross::core {

enum class ProblemKind {
    connection_lost,             // the connection to the other device broke
    update_this_device,          // the other device's version is too new for this one
    update_other_device,         // the other device's version is too old for this one
    remote_control_denied,       // GNOME's dialog was declined or not answered
    remote_control_stopped,      // stopped in GNOME, or the session or portal ended
    remote_control_unavailable,  // no portal, no Wayland session, or no input devices
    capture_blocked,             // an app running as administrator is in front on Windows
    cannot_be_controlled,        // the other device reports a problem this version does not know
    not_paired,                  // the other device refused this one's certificate
    setup,                       // the link file is missing something, or another local problem
};

// What "Fix it" does.
enum class FixAction {
    try_again,         // this engine starts sharing again
    ask_other_device,  // the other device starts sharing again (and may show a dialog)
    open_link,         // opens `Fix::link` in the browser
    open_pairing,      // the settings app shows how to pair
};

struct Fix {
    std::string label;  // the button's text
    FixAction action = FixAction::try_again;
    std::string link;  // for open_link

    friend bool operator==(const Fix&, const Fix&) = default;
};

struct Problem {
    ProblemKind kind = ProblemKind::setup;
    bool on_other_device = false;  // where it happened; the fix may still run here
    std::string title;             // a short sentence, for the notification and the tray
    std::string details;           // what happened and what to do
    Fix fix;

    friend bool operator==(const Problem&, const Problem&) = default;
};

// Where the downloads and the help are.
inline constexpr std::string_view releases_link = "https://github.com/aryan285patyal/EdgeCross/releases/latest";
inline constexpr std::string_view problems_help_link =
    "https://github.com/aryan285patyal/EdgeCross/blob/main/docs/problems.md";

// A problem on this device. `other_device` is what to call the other one; it
// may be empty if it is not known.
[[nodiscard]] Problem problem_here(ProblemKind kind, std::string_view other_device);

// A problem the other device has, called `other_device`, as this device shows it.
[[nodiscard]] Problem problem_there(ProblemKind kind, std::string_view other_device);

// A local problem with its own explanation, such as an unreadable link file.
[[nodiscard]] Problem setup_problem(std::string details);

// For the local API (docs/ipc.md).
[[nodiscard]] nlohmann::json to_json(const Problem& problem);
[[nodiscard]] std::string_view to_string(FixAction action);

}  // namespace edgecross::core
