#include "edgecross/core/diagnostics.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace edgecross::core {
namespace {

DiagnosticsInput input() {
    DiagnosticsInput in;
    in.version = "0.1.0";
    in.system = "Ubuntu 26.04 LTS";
    in.created_at = 1765787445000;
    in.this_device = "sam-laptop";
    in.other_devices = {"Ubuntu", "Ubuntu Desk"};
    in.home = "/home/sam";
    return in;
}

TEST(Anonymiser, ReplacesNamesAsWholeWordsLongestFirst) {
    const Anonymiser anonymise(input());
    EXPECT_EQ(anonymise("sam-laptop controls Ubuntu Desk, not Ubuntu or Ubuntu2."),
              "this PC controls PC 2, not PC 1 or Ubuntu2.");
}

TEST(Anonymiser, RemovesAddressesAndTheHomeFolder) {
    const Anonymiser anonymise(input());
    EXPECT_EQ(anonymise("Found Ubuntu at 192.168.1.20:4242."), "Found PC 1 at <address>:4242.");
    EXPECT_EQ(anonymise("Found Ubuntu at [fe80::1a2b:3c4d]:4242."), "Found PC 1 at [<address>]:4242.");
    EXPECT_EQ(anonymise("Listening on 2001:db8:0:1:0:0:0:1."), "Listening on <address>.");
    EXPECT_EQ(anonymise("Cannot read /home/sam/.config/edgecross/link.json."),
              "Cannot read ~/.config/edgecross/link.json.");
}

TEST(Anonymiser, LeavesTimesAndCodeAlone) {
    const Anonymiser anonymise(input());
    const std::string line = "2026-12-15T09:30:00.123Z error std::abc failed in core::Tray at 10:20:30";
    EXPECT_EQ(anonymise(line), line);
}

TEST(Diagnostics, BundlesVersionsSettingsAndLogsWithoutNames) {
    DiagnosticsInput in = input();
    in.files = {{"link.json", R"({"device_name":"sam-laptop","hotkeys":{"Ubuntu":"Ctrl+Alt+2"},"speed":{"Ubuntu":1.5}})"},
                {"layout.json", "not json from Ubuntu"}};
    in.logs = {{"engine.1.log", "info Connected to Ubuntu.\n"}, {"engine.log", "info Paired with Ubuntu Desk.\n"}};
    const nlohmann::json bundle = diagnostics(in);
    EXPECT_EQ(bundle["engine"]["version"], "0.1.0");
    EXPECT_EQ(bundle["engine"]["system"], "Ubuntu 26.04 LTS");  // the system as it is
    EXPECT_EQ(bundle["pairedDevices"], 2);
    EXPECT_EQ(bundle["files"]["link.json"],
              nlohmann::json::parse(
                  R"({"device_name":"this PC","hotkeys":{"PC 1":"Ctrl+Alt+2"},"speed":{"PC 1":1.5}})"));
    EXPECT_EQ(bundle["files"]["layout.json"], "not json from PC 1");
    EXPECT_EQ(bundle["logs"]["engine.1.log"], "info Connected to PC 1.\n");
    EXPECT_EQ(bundle["logs"]["engine.log"], "info Paired with PC 2.\n");
    const std::string text = bundle.dump();
    EXPECT_EQ(text.find("sam"), std::string::npos);
}

TEST(Diagnostics, LeavesCertificatesOut) {
    DiagnosticsInput in = input();
    in.files = {{"paired.json", R"({"devices":[{"name":"Ubuntu","certificate":"MIIB"}]})"}};
    const nlohmann::json bundle = diagnostics(in);
    EXPECT_EQ(bundle["files"]["paired.json"]["devices"][0]["certificate"], "<removed>");
    EXPECT_EQ(bundle["files"]["paired.json"]["devices"][0]["name"], "PC 1");
}

TEST(LinkChanges, LogsConnectionsAndSwitches) {
    using Phase = LinkState::Phase;
    const LinkState waiting;
    const LinkState connected{Phase::connected, "Ubuntu", false};
    const LinkState controlling{Phase::controlling, "Ubuntu", false};
    const LinkState locked{Phase::controlling, "Ubuntu", true};
    EXPECT_EQ(link_changes(waiting, connected), (std::vector<LogEntry>{{LogLevel::info, "Connected to Ubuntu."}}));
    EXPECT_EQ(link_changes(connected, controlling), (std::vector<LogEntry>{{LogLevel::info, "Switched to Ubuntu."}}));
    EXPECT_EQ(link_changes(controlling, locked), (std::vector<LogEntry>{{LogLevel::info, "The pointer is locked."}}));
    EXPECT_EQ(link_changes(controlling, connected),
              (std::vector<LogEntry>{{LogLevel::info, "Switched back from Ubuntu."}}));
    EXPECT_EQ(link_changes(connected, waiting),
              (std::vector<LogEntry>{{LogLevel::info, "Disconnected from Ubuntu."}}));
    EXPECT_TRUE(link_changes(connected, connected).empty());
}

TEST(LinkChanges, LogsProblemsOnceAndWhenTheyAreGone) {
    LinkState broken;
    broken.problem = Problem{ProblemKind::setup, true, "Ubuntu cannot take input.", "", {}};
    const std::vector<LogEntry> appeared = link_changes(LinkState{}, broken);
    ASSERT_EQ(appeared.size(), 1U);
    EXPECT_EQ(appeared[0].level, LogLevel::warning);
    EXPECT_EQ(appeared[0].text, "Ubuntu cannot take input. (on the other device)");
    EXPECT_TRUE(link_changes(broken, broken).empty());
    EXPECT_EQ(link_changes(broken, LinkState{}),
              (std::vector<LogEntry>{{LogLevel::info, "The problem is gone: Ubuntu cannot take input."}}));
}

TEST(Diagnostics, ExportIsALocalApiMethod) {
    JsonRpcDispatcher dispatcher;
    register_diagnostics_method(dispatcher, [] { return input(); });
    const auto reply = dispatcher.handle(R"({"jsonrpc":"2.0","id":1,"method":"diagnostics.export"})");
    ASSERT_TRUE(reply);
    const nlohmann::json answer = nlohmann::json::parse(*reply);
    EXPECT_EQ(answer["result"]["engine"]["version"], "0.1.0");
}

}  // namespace
}  // namespace edgecross::core
