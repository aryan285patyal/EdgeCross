#include "edgecross/core/layout_api.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <string>

using namespace edgecross::core;
using nlohmann::json;

namespace {

class LayoutApiTest : public ::testing::Test {
protected:
    LayoutApiTest() {
        register_layout_methods(dispatcher, {[this] { return view; }, [this](const LayoutConfig& config) {
                                                 edited = config;
                                             }});
    }

    json call(const std::string& method, const json& params = json::object()) {
        const json request{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}};
        return json::parse(dispatcher.handle(request.dump()).value());
    }

    JsonRpcDispatcher dispatcher;
    LayoutView view{{{"Windows", true, false, {{"DISPLAY1", {0, 0}, {3840, 2160}, {600, 340}}}},
                     {"Ubuntu", false, true, {{"DP-1", {0, 0}, {1920, 1080}, {500, 280}}}}},
                    {{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {600, 30}}}}, 1734567890123, "Ubuntu"}};
    std::optional<LayoutConfig> edited;
};

}  // namespace

TEST_F(LayoutApiTest, ShowsTheDevicesTheirMonitorsAndThePlacements) {
    const json result = call("layout.get")["result"];
    EXPECT_EQ(result["devices"][0],
              (json{{"name", "Windows"},
                    {"here", true},
                    {"connected", false},
                    {"monitors", {{{"name", "DISPLAY1"}, {"width", 3840.0}, {"height", 2160.0}, {"widthMm", 600.0}, {"heightMm", 340.0}}}}}));
    EXPECT_EQ(result["devices"][1]["connected"], true);
    EXPECT_EQ(result["placements"][1], (json{{"device", "Ubuntu"}, {"monitor", "DP-1"}, {"x", 600.0}, {"y", 30.0}}));
    EXPECT_EQ(result["editedAt"], 1734567890123u);
    EXPECT_EQ(result["editedBy"], "Ubuntu");
}

TEST_F(LayoutApiTest, ALayoutThatWasNeverEditedSaysSo) {
    view.layout = {};
    const json result = call("layout.get")["result"];
    EXPECT_EQ(result["placements"], json::array());
    EXPECT_EQ(result["editedAt"], nullptr);
    EXPECT_EQ(result["editedBy"], nullptr);
}

TEST_F(LayoutApiTest, SavesPlacements) {
    const json placements = {{{"device", "Windows"}, {"monitor", "DISPLAY1"}, {"x", 0}, {"y", 0}},
                             {{"device", "Ubuntu"}, {"monitor", "DP-1"}, {"x", -500}, {"y", 10.5}}};
    EXPECT_EQ(call("layout.set", {{"placements", placements}})["result"], json::object());
    ASSERT_TRUE(edited);
    ASSERT_EQ(edited->placements.size(), 2u);
    EXPECT_EQ(edited->placements[1].at, (Point{-500, 10.5}));
}

TEST_F(LayoutApiTest, RefusesOverlapsAndNonsense) {
    const json overlap = {{{"device", "Windows"}, {"monitor", "DISPLAY1"}, {"x", 0}, {"y", 0}},
                          {{"device", "Ubuntu"}, {"monitor", "DP-1"}, {"x", 100}, {"y", 0}}};
    const json answer = call("layout.set", {{"placements", overlap}});
    EXPECT_EQ(answer["error"]["code"], rpc_error::invalid_params);
    EXPECT_EQ(answer["error"]["message"], "The monitors DISPLAY1 and DP-1 overlap. Move one so that they only touch.");
    EXPECT_EQ(call("layout.set", {{"placements", {{{"device", "Windows"}}}}})["error"]["message"],
              "\"monitor\" must be a text");
    EXPECT_EQ(call("layout.set")["error"]["message"], "\"placements\" must be a list");
    EXPECT_FALSE(edited);
}
