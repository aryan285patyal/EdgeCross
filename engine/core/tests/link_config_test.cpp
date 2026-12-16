#include "edgecross/core/link_config.hpp"

#include <gtest/gtest.h>

#include <map>
#include <stdexcept>
#include <string>

using namespace edgecross::core;

namespace {

const std::filesystem::path folder = "some/folder";

std::string config_with(const std::string& role) {
    return R"({"device_name": "Desk", "certificate": "device.crt", "private_key": "device.key",
               "peer_certificate": "peer.crt", )" + role + "}";
}

std::string error_of(const std::string& json) {
    try {
        (void)parse_link_config(json, folder);
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
    return "(no error)";
}

}  // namespace

TEST(LinkConfig, ReadsTheConnectingSide) {
    const LinkConfig config = parse_link_config(config_with(R"("connect": "192.168.1.20:5000")"), folder);
    EXPECT_EQ(std::get<ConnectTo>(config.role), (ConnectTo{"192.168.1.20", 5000}));
    EXPECT_EQ(config.device_name, "Desk");
    EXPECT_EQ(config.certificate, folder / "device.crt");
    EXPECT_EQ(config.private_key, folder / "device.key");
    EXPECT_EQ(config.peer_certificate, folder / "peer.crt");
}

TEST(LinkConfig, ReadsTheListeningSide) {
    EXPECT_EQ(std::get<ListenOn>(parse_link_config(config_with(R"("listen": 5000)"), folder).role),
              (ListenOn{5000}));
}

TEST(LinkConfig, AddressForms) {
    const auto connect_to = [](const std::string& address) {
        return std::get<ConnectTo>(parse_link_config(config_with("\"connect\": \"" + address + "\""), folder).role);
    };
    EXPECT_EQ(connect_to("ubuntu.local"), (ConnectTo{"ubuntu.local", default_link_port}));
    EXPECT_EQ(connect_to("[fe80::1]:5000"), (ConnectTo{"fe80::1", 5000}));
    EXPECT_EQ(connect_to("[fe80::1]"), (ConnectTo{"fe80::1", default_link_port}));
    EXPECT_EQ(connect_to("fe80::1"), (ConnectTo{"fe80::1", default_link_port}));
}

TEST(LinkConfig, KeepsAbsolutePaths) {
    const auto absolute = std::filesystem::absolute("elsewhere/device.crt");
    const std::string json = R"({"device_name": "Desk", "certificate": ")" + absolute.generic_string() +
                             R"(", "private_key": "k", "peer_certificate": "p", "listen": 1})";
    EXPECT_EQ(parse_link_config(json, folder).certificate, absolute);
}

TEST(LinkConfig, ErrorsNameTheProblem) {
    EXPECT_NE(error_of("{").find("not valid JSON"), std::string::npos);
    EXPECT_NE(error_of("[]").find("object"), std::string::npos);
    EXPECT_NE(error_of(R"({"listen": 1})").find("device_name"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("other": 1)")).find("\"connect\" or \"listen\""), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("listen": 1, "connect": "a")")).find("\"connect\" or \"listen\""),
              std::string::npos);
    EXPECT_NE(error_of(config_with(R"("listen": 70000)")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("listen": "x")")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": "host:0")")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": "host:12x")")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": ":5000")")).find("connect"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": "[fe80::1")")).find("connect"), std::string::npos);
}

TEST(LinkConfig, ReadsTheLayoutAndHotkeys) {
    const LinkConfig config = parse_link_config(config_with(R"("connect": "ubuntu",
        "layout": {"dead_corner": 35,
                   "monitors": [{"device": "Desk", "monitor": "DISPLAY1", "x": 0, "y": 0},
                                {"device": "Ubuntu", "monitor": "DP-1", "x": 301, "y": -20.5}]},
        "hotkeys": {"Ubuntu": "Ctrl+Alt+2", "Desk": "Ctrl+Alt+1"})"), folder);
    ASSERT_TRUE(config.layout);
    ASSERT_EQ(config.layout->placements.size(), 2u);
    EXPECT_EQ(config.layout->placements[1].device, "Ubuntu");
    EXPECT_EQ(config.layout->placements[1].monitor, "DP-1");
    EXPECT_EQ(config.layout->placements[1].at, (Point{301, -20.5}));
    EXPECT_EQ(config.switching.dead_corner, 35);
    EXPECT_EQ(config.switching.to_remote, parse_hotkey("Ctrl+Alt+2"));
    EXPECT_EQ(config.switching.to_local, parse_hotkey("Ctrl+Alt+1"));
}

TEST(LinkConfig, TheLayoutAndHotkeysAreOptional) {
    const LinkConfig config = parse_link_config(config_with(R"("connect": "ubuntu")"), folder);
    EXPECT_FALSE(config.layout);
    EXPECT_EQ(config.switching.dead_corner, 20);
    EXPECT_FALSE(config.switching.to_local);
    EXPECT_FALSE(config.switching.to_remote);
}

TEST(LinkConfig, NamesProblemsInTheLayoutAndHotkeys) {
    const auto error_with = [](const std::string& more) {
        return error_of(config_with(R"("connect": "ubuntu", )" + more));
    };
    EXPECT_EQ(error_with(R"("layout": [])"), "\"layout\" must be a JSON object");
    EXPECT_EQ(error_with(R"("layout": {})"), "\"layout\" needs a list of \"monitors\"");
    EXPECT_EQ(error_with(R"("layout": {"monitors": [{"device": "D", "monitor": "M", "x": "0", "y": 0}]})"),
              "\"x\" in \"layout\" is missing or not a number");
    EXPECT_EQ(error_with(R"("layout": {"dead_corner": -1,
                                        "monitors": [{"device": "D", "monitor": "M", "x": 0, "y": 0}]})"),
              "\"dead_corner\" must not be negative");
    EXPECT_EQ(error_with(R"("hotkeys": {"Ubuntu": 2})"), "the hotkey for Ubuntu is not a text");
    EXPECT_EQ(error_with(R"("hotkeys": {"Ubuntu": "2"})"),
              "the hotkey \"2\" needs at least one of Ctrl, Alt, Shift and Win");
    EXPECT_EQ(error_with(R"("hotkeys": {"Ubuntu": "Alt+2", "Mac": "Alt+3"})"),
              "\"hotkeys\" names more than one other PC");
    EXPECT_EQ(error_with(R"("hotkeys": {"Ubuntu": "Alt+2", "Desk": "Ctrl+Alt+2"})"),
              "both hotkeys end with the same key");
    EXPECT_EQ(error_with(R"("hotkeys": {"Ubuntu": "Ctrl+F12"})"),
              "the hotkey for Ubuntu ends with F12, which Ctrl+Alt+F12 already uses");
    EXPECT_EQ(error_of(config_with(R"("listen": 1, "hotkeys": {})")),
              "\"hotkeys\" belongs in the link file of the PC with the keyboard and mouse");
}

TEST(LinkSettings, ReadsTheSettingsOfTheSettingsScreen) {
    const LinkConfig config = parse_link_settings(
        R"({"dead_corner": 0, "lock_key": "Pause", "speed": {"Ubuntu": 1.5},
            "hotkeys": {"Windows": "Ctrl+Alt+1", "Ubuntu": "Ctrl+Alt+2"}})",
        "Windows");
    EXPECT_EQ(config.switching.dead_corner, 0);
    EXPECT_EQ(config.switching.lock_key, hid::pause);
    EXPECT_EQ(config.speeds, (std::map<std::string, double>{{"Ubuntu", 1.5}}));
    ASSERT_TRUE(config.switching.to_remote);
    EXPECT_EQ(config.switching.to_remote->key, hid::digit_1 + 1);

    const LinkConfig defaults = parse_link_settings("{}", "Windows");
    EXPECT_EQ(defaults.switching.dead_corner, 20);
    EXPECT_EQ(defaults.switching.lock_key, hid::scroll_lock);
    EXPECT_TRUE(defaults.speeds.empty());
    EXPECT_EQ(parse_link_settings(R"({"lock_key": "none"})", "Windows").switching.lock_key, std::nullopt);
}

TEST(LinkSettings, RefusesSettingsOutsideTheirLimits) {
    const auto refusal = [](const char* text) {
        try {
            (void)parse_link_settings(text, "Windows");
        } catch (const std::invalid_argument& error) {
            return std::string(error.what());
        }
        return std::string("accepted");
    };
    EXPECT_EQ(refusal(R"({"dead_corner": 500})"), "\"dead_corner\" must be from 0 to 200 pixels");
    EXPECT_EQ(refusal(R"({"lock_key": "Caps Lock"})"), "\"lock_key\" must be \"Scroll Lock\", \"Pause\" or \"none\"");
    EXPECT_EQ(refusal(R"({"speed": {"Ubuntu": 10}})"), "the speed for Ubuntu must be a number from 0.25 to 4");
}

TEST(LockKey, NamesGoBothWays) {
    for (const std::string_view name : lock_key_names) EXPECT_EQ(lock_key_name(parse_lock_key(name)), name);
}

TEST(LinkSettings, ClipboardSharingIsOnUnlessTurnedOff) {
    EXPECT_TRUE(parse_link_settings("{}", "Desk").share_clipboard);
    EXPECT_FALSE(parse_link_settings(R"({"share_clipboard": false})", "Desk").share_clipboard);
    EXPECT_THROW((void)parse_link_settings(R"({"share_clipboard": "off"})", "Desk"), std::invalid_argument);
}
