#include "edgecross/core/problem.hpp"

#include <gtest/gtest.h>

#include <string>

#include "edgecross/core/peer_link.hpp"

using namespace edgecross::core;

namespace {

constexpr ProblemKind every_kind[] = {
    ProblemKind::connection_lost,       ProblemKind::update_this_device,     ProblemKind::update_other_device,
    ProblemKind::remote_control_denied, ProblemKind::remote_control_stopped, ProblemKind::remote_control_unavailable,
    ProblemKind::capture_blocked,       ProblemKind::cannot_be_controlled,   ProblemKind::not_paired,
    ProblemKind::setup,
};

bool mentions(const std::string& text, const std::string& word) { return text.find(word) != std::string::npos; }

}  // namespace

TEST(Problem, EveryProblemSaysWhatToDo) {
    for (const ProblemKind kind : every_kind) {
        for (const Problem& problem : {problem_here(kind, "Ubuntu"), problem_there(kind, "Ubuntu")}) {
            SCOPED_TRACE(problem.title);
            EXPECT_FALSE(problem.title.empty());
            EXPECT_FALSE(problem.details.empty());
            EXPECT_FALSE(problem.fix.label.empty());
            EXPECT_EQ(problem.fix.action == FixAction::open_link, !problem.fix.link.empty());
            EXPECT_NE(problem.title.back(), '.');  // a title, also in the tray menu
        }
    }
}

TEST(Problem, NamesTheOtherDevice) {
    EXPECT_EQ(problem_here(ProblemKind::connection_lost, "Ubuntu").title, "The connection to Ubuntu was lost");
    EXPECT_EQ(problem_here(ProblemKind::connection_lost, "").title, "The connection to the other PC was lost");
    EXPECT_EQ(problem_there(ProblemKind::remote_control_denied, "").title, "The other PC did not allow remote control");
    EXPECT_EQ(problem_here(ProblemKind::update_other_device, "Ubuntu").title, "Update EdgeCross on Ubuntu");
}

TEST(Problem, KnowsWhereItHappened) {
    EXPECT_FALSE(problem_here(ProblemKind::remote_control_denied, "Windows").on_other_device);
    EXPECT_TRUE(problem_there(ProblemKind::remote_control_denied, "Ubuntu").on_other_device);
    // Both devices see these the same way, so they are always "here".
    EXPECT_FALSE(problem_there(ProblemKind::connection_lost, "Ubuntu").on_other_device);
}

TEST(Problem, TheFixRunsWhereItCan) {
    EXPECT_EQ(problem_here(ProblemKind::remote_control_denied, "Windows").fix.action, FixAction::try_again);
    const Problem there = problem_there(ProblemKind::remote_control_denied, "Ubuntu");
    EXPECT_EQ(there.fix.action, FixAction::ask_other_device);
    EXPECT_EQ(there.fix.label, "Ask Ubuntu again");
    const Problem update = problem_here(ProblemKind::update_this_device, "Ubuntu");
    EXPECT_EQ(update.fix.action, FixAction::open_link);
    EXPECT_EQ(update.fix.link, releases_link);
    EXPECT_TRUE(mentions(problem_here(ProblemKind::capture_blocked, "Ubuntu").fix.link, "docs/problems.md#"));
}

TEST(Problem, KeepsItsOwnExplanationForSetupProblems) {
    const Problem problem = setup_problem("cannot read link.json");
    EXPECT_EQ(problem.details, "cannot read link.json");
    EXPECT_EQ(problem.fix.action, FixAction::try_again);
}

TEST(Problem, BecomesJsonForTheSettingsApp) {
    const nlohmann::json json = to_json(problem_there(ProblemKind::remote_control_stopped, "Ubuntu"));
    EXPECT_EQ(json["kind"], "remote-control-stopped");
    EXPECT_EQ(json["device"], "other");
    EXPECT_EQ(json["title"], "Remote control was stopped on Ubuntu");
    EXPECT_EQ(json["fix"]["action"], "ask-other-device");
    EXPECT_FALSE(json["fix"].contains("link"));
    const nlohmann::json update = to_json(problem_here(ProblemKind::update_this_device, "Ubuntu"));
    EXPECT_EQ(update["device"], "this");
    EXPECT_EQ(update["fix"]["action"], "open-link");
    EXPECT_EQ(update["fix"]["link"], std::string(releases_link));
}

TEST(Problem, KindsSurviveTheWire) {
    for (const ProblemKind kind : {ProblemKind::remote_control_denied, ProblemKind::remote_control_stopped,
                                   ProblemKind::remote_control_unavailable, ProblemKind::capture_blocked}) {
        EXPECT_EQ(from_wire(to_wire(kind)), kind);
    }
    // A kind from a newer version.
    EXPECT_EQ(from_wire(static_cast<edgecross::v1::ProblemKind>(99)), ProblemKind::cannot_be_controlled);
}

TEST(Problem, ARefusedPcOpensPairing) {
    const Problem problem = problem_here(ProblemKind::not_paired, "Ubuntu");
    EXPECT_EQ(problem.title, "Ubuntu does not accept this PC");
    EXPECT_EQ(problem.fix.action, FixAction::open_pairing);
    EXPECT_EQ(to_json(problem)["kind"], "not-paired");
    EXPECT_EQ(to_json(problem)["fix"]["action"], "open-pairing");
}
