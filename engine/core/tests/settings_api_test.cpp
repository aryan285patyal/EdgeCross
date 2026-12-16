#include "edgecross/core/settings_api.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <string>

using namespace edgecross::core;
using nlohmann::json;

namespace {

class SettingsApiTest : public ::testing::Test {
protected:
    SettingsApiTest() {
        register_settings_methods(dispatcher, {[this] { return view; },
                                               [this](const json& file) {
                                                   saved = file;
                                                   view.file = file;
                                               },
                                               [this](bool on) { view.autostart = on; }});
    }

    json call(const std::string& method, const json& params = json::object()) {
        const json request{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}};
        return json::parse(dispatcher.handle(request.dump()).value());
    }

    JsonRpcDispatcher dispatcher;
    SettingsView view{json{{"device_name", "Windows"}, {"listen", 24851}, {"hotkeys", {{"Ubuntu", "Ctrl+Alt+2"}}}},
                      "Windows",
                      {"Ubuntu"},
                      true,
                      true,
                      {}};
    std::optional<json> saved;
};

}  // namespace

TEST_F(SettingsApiTest, ShowsTheSettingsWithTheirDefaults) {
    const json result = call("settings.get")["result"];
    EXPECT_EQ(result["controls"], true);
    EXPECT_EQ(result["deadCorner"], 20);
    EXPECT_EQ(result["lockKey"], "Scroll Lock");
    EXPECT_EQ(result["lockKeys"], (json{"Scroll Lock", "Pause", "none"}));
    EXPECT_EQ(result["autostart"], true);
    EXPECT_EQ(result["shareClipboard"], true);
    EXPECT_EQ(result["devices"],
              (json{{{"name", "Windows"}, {"here", true}, {"hotkey", nullptr}, {"speed", nullptr}},
                    {{"name", "Ubuntu"}, {"here", false}, {"hotkey", "Ctrl+Alt+2"}, {"speed", 1.0}}}));
    EXPECT_EQ(result["limits"], (json{{"deadCorner", 200}, {"minSpeed", 0.25}, {"maxSpeed", 4}}));
    EXPECT_EQ(result["problem"], nullptr);
}

TEST_F(SettingsApiTest, SavesChangesAndKeepsTheRestOfTheFile) {
    const json answer = call("settings.set", {{"deadCorner", 0},
                                              {"lockKey", "Pause"},
                                              {"hotkeys", {{"Windows", "Ctrl+Alt+1"}, {"Ubuntu", nullptr}}},
                                              {"speeds", {{"Ubuntu", 1.5}}}});
    EXPECT_EQ(answer["result"], json::object());
    ASSERT_TRUE(saved);
    EXPECT_EQ(*saved, (json{{"device_name", "Windows"},
                            {"listen", 24851},
                            {"dead_corner", 0},
                            {"lock_key", "Pause"},
                            {"hotkeys", {{"Windows", "Ctrl+Alt+1"}}},
                            {"speed", {{"Ubuntu", 1.5}}}}));
    const json result = call("settings.get")["result"];
    EXPECT_EQ(result["devices"][1]["speed"], 1.5);

    call("settings.set", {{"speeds", {{"Ubuntu", 1}}}, {"hotkeys", {{"Windows", ""}}}});
    EXPECT_FALSE(saved->contains("speed"));  // back to the default
    EXPECT_FALSE(saved->contains("hotkeys"));
}

TEST_F(SettingsApiTest, RefusesWhatIsNotAllowedWithASentence) {
    const json answer = call("settings.set", {{"hotkeys", {{"Ubuntu", "Ctrl+Alt+F12"}}}});
    EXPECT_EQ(answer["error"]["code"], -32602);
    EXPECT_EQ(answer["error"]["message"], "The hotkey for Ubuntu ends with F12, which Ctrl+Alt+F12 already uses.");
    EXPECT_EQ(call("settings.set", {{"deadCorner", 999}})["error"]["message"],
              "\"dead_corner\" must be from 0 to 200 pixels.");
    EXPECT_EQ(call("settings.set", {{"autostart", "yes"}})["error"]["code"], -32602);
    EXPECT_FALSE(saved);
}

TEST_F(SettingsApiTest, SwitchesAutostartWithoutTouchingTheFile) {
    call("settings.set", {{"autostart", false}});
    EXPECT_EQ(view.autostart, false);
    EXPECT_FALSE(saved);
}

TEST_F(SettingsApiTest, SaysWhenTheFileCannotBeUsedAndShowsTheDefaults) {
    view.file = {{"lock_key", "Caps Lock"}};
    const json result = call("settings.get")["result"];
    EXPECT_EQ(result["lockKey"], "Scroll Lock");
    EXPECT_EQ(result["problem"],
              "link.json cannot be used: \"lock_key\" must be \"Scroll Lock\", \"Pause\" or \"none\".");
    // Fixing it through the Settings screen works.
    EXPECT_EQ(call("settings.set", {{"lockKey", "none"}})["result"], json::object());
}

TEST_F(SettingsApiTest, TurnsClipboardSharingOffAndOn) {
    EXPECT_EQ(call("settings.set", {{"shareClipboard", false}})["result"], json::object());
    EXPECT_EQ((*saved)["share_clipboard"], false);
    EXPECT_EQ(call("settings.get")["result"]["shareClipboard"], false);
    EXPECT_EQ(call("settings.set", {{"shareClipboard", "no"}})["error"]["code"], -32602);
}
