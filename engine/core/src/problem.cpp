#include "edgecross/core/problem.hpp"

#include <utility>

namespace edgecross::core {

namespace {

std::string name_of(std::string_view other_device) {
    return other_device.empty() ? std::string("the other PC") : std::string(other_device);
}

// The same name at the start of a sentence.
std::string capitalized(std::string name) {
    if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') name[0] = static_cast<char>(name[0] - 'a' + 'A');
    return name;
}

std::string help(std::string_view anchor) { return std::string(problems_help_link) + "#" + std::string(anchor); }

Fix get_update() { return {"Get the update", FixAction::open_link, std::string(releases_link)}; }

}  // namespace

Problem problem_here(ProblemKind kind, std::string_view other_device) {
    const std::string other = name_of(other_device);
    switch (kind) {
        case ProblemKind::connection_lost:
            return {kind, false, "The connection to " + other + " was lost",
                    "The keyboard and mouse work on this PC again. EdgeCross keeps trying to connect. Check that " +
                        other + " is switched on, signed in and on the same network.",
                    {"Try again", FixAction::try_again, {}}};
        case ProblemKind::update_this_device:
            return {kind, false, "Update EdgeCross on this PC",
                    capitalized(other) +
                        " has a newer EdgeCross that does not work with the one on this PC. Install the same "
                        "version on both PCs.",
                    get_update()};
        case ProblemKind::update_other_device:
            return {kind, false, "Update EdgeCross on " + other,
                    capitalized(other) +
                        " has an older EdgeCross that does not work with the one on this PC. Install the same "
                        "version on both PCs.",
                    get_update()};
        case ProblemKind::remote_control_denied:
            return {kind, false, "Remote control was not allowed",
                    "GNOME asked whether EdgeCross may control this PC, and the answer was no, or nobody answered. "
                    "Click Fix it, then choose \"Share\" in GNOME's dialog.",
                    {"Ask again", FixAction::try_again, {}}};
        case ProblemKind::remote_control_stopped:
            return {kind, false, "Remote control was stopped",
                    "Remote control was stopped in GNOME's top bar, or the session that allowed it ended. "
                    "EdgeCross waits until you start it again.",
                    {"Start again", FixAction::try_again, {}}};
        case ProblemKind::remote_control_unavailable:
            return {kind, false, "Remote control is not available",
                    "EdgeCross needs GNOME on Wayland: sign in with \"Ubuntu\", not \"Ubuntu on Xorg\". Right after "
                    "the login GNOME may need a moment; EdgeCross tries again every 10 seconds.",
                    {"Try again", FixAction::try_again, {}}};
        case ProblemKind::capture_blocked:
            return {kind, false, "An app running as administrator is in front",
                    "Windows does not let EdgeCross see the keyboard and mouse while that app is active, so they "
                    "cannot move to " + other + ". Click another window, or close the app.",
                    {"Learn more", FixAction::open_link, help("an-app-running-as-administrator-is-in-front")}};
        case ProblemKind::not_paired:
            return {kind, false, capitalized(other) + " does not accept this PC",
                    "The pairing was removed on " + other + ", or EdgeCross was set up again there. Remove " + other +
                        " from the paired devices on this PC, then pair the PCs again.",
                    {"Pair again", FixAction::open_pairing, {}}};
        case ProblemKind::cannot_be_controlled:
        case ProblemKind::setup: break;
    }
    return setup_problem("Something stopped EdgeCross from sharing the keyboard and mouse.");
}

Problem problem_there(ProblemKind kind, std::string_view other_device) {
    const std::string other = name_of(other_device);
    const Fix ask_again{"Ask " + other + " again", FixAction::ask_other_device, {}};
    switch (kind) {
        case ProblemKind::remote_control_denied:
            return {kind, true, capitalized(other) + " did not allow remote control",
                    "GNOME on " + other +
                        " asked whether EdgeCross may control it, and the answer was no, or nobody answered. Click "
                        "Fix it, then choose \"Share\" in the dialog on " + other +
                        "'s screen, with its own mouse or keyboard.",
                    ask_again};
        case ProblemKind::remote_control_stopped:
            return {kind, true, "Remote control was stopped on " + other,
                    "Remote control was stopped in GNOME's top bar on " + other +
                        ", or the session that allowed it ended. Click Fix it to start it again; GNOME may ask on " +
                        other + "'s screen.",
                    {"Start again", FixAction::ask_other_device, {}}};
        case ProblemKind::remote_control_unavailable:
            return {kind, true, capitalized(other) + " cannot be controlled",
                    "GNOME's remote control is not available on " + other +
                        ". It needs GNOME on Wayland: sign in there with \"Ubuntu\", not \"Ubuntu on Xorg\".",
                    ask_again};
        case ProblemKind::capture_blocked:
            return {kind, true, capitalized(other) + " cannot share its keyboard and mouse right now",
                    "An app running as administrator is in front on " + other +
                        ", and Windows does not let EdgeCross see the keyboard and mouse while it is. Click another "
                        "window there, or close the app.",
                    {"Learn more", FixAction::open_link, help("an-app-running-as-administrator-is-in-front")}};
        case ProblemKind::cannot_be_controlled:
            return {kind, true, capitalized(other) + " cannot be controlled right now",
                    capitalized(other) + " reported a problem. Its own tray icon says more.", ask_again};
        case ProblemKind::connection_lost:
        case ProblemKind::update_this_device:
        case ProblemKind::update_other_device:
        case ProblemKind::not_paired:
        case ProblemKind::setup: break;
    }
    return problem_here(kind, other_device);  // both devices see these the same way
}

Problem setup_problem(std::string details) {
    return {ProblemKind::setup, false, "EdgeCross cannot share the keyboard and mouse", std::move(details),
            {"Try again", FixAction::try_again, {}}};
}

std::string_view to_string(FixAction action) {
    switch (action) {
        case FixAction::try_again: return "try-again";
        case FixAction::ask_other_device: return "ask-other-device";
        case FixAction::open_link: return "open-link";
        case FixAction::open_pairing: return "open-pairing";
    }
    return "try-again";
}

namespace {

std::string_view to_string(ProblemKind kind) {
    switch (kind) {
        case ProblemKind::connection_lost: return "connection-lost";
        case ProblemKind::update_this_device: return "update-this-device";
        case ProblemKind::update_other_device: return "update-other-device";
        case ProblemKind::remote_control_denied: return "remote-control-denied";
        case ProblemKind::remote_control_stopped: return "remote-control-stopped";
        case ProblemKind::remote_control_unavailable: return "remote-control-unavailable";
        case ProblemKind::capture_blocked: return "capture-blocked";
        case ProblemKind::cannot_be_controlled: return "cannot-be-controlled";
        case ProblemKind::not_paired: return "not-paired";
        case ProblemKind::setup: return "setup";
    }
    return "setup";
}

}  // namespace

nlohmann::json to_json(const Problem& problem) {
    nlohmann::json fix{{"label", problem.fix.label}, {"action", to_string(problem.fix.action)}};
    if (problem.fix.action == FixAction::open_link) fix["link"] = problem.fix.link;
    return {{"kind", to_string(problem.kind)},
            {"device", problem.on_other_device ? "other" : "this"},
            {"title", problem.title},
            {"details", problem.details},
            {"fix", std::move(fix)}};
}

}  // namespace edgecross::core
