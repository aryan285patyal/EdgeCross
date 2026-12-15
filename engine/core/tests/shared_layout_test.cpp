#include "edgecross/core/shared_layout.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>

using namespace edgecross;
using namespace edgecross::core;

namespace {

const Monitor wide{"DISPLAY1", {0, 0}, {3840, 2160}, {600, 340}};
const Monitor small{"DP-1", {0, 0}, {1920, 1080}, {500, 280}};

SharedLayout side_by_side(std::uint64_t at, std::string by = "Windows") {
    return {{{{"Windows", "DISPLAY1", {0, 0}}, {"Ubuntu", "DP-1", {600, 30}}}}, at, std::move(by)};
}

}  // namespace

TEST(SharedLayout, TheNewestEditWinsAndTiesAreDecidedTheSameEverywhere) {
    EXPECT_TRUE(replaces(side_by_side(2), side_by_side(1)));
    EXPECT_FALSE(replaces(side_by_side(1), side_by_side(2)));
    EXPECT_FALSE(replaces(side_by_side(1), side_by_side(1)));  // the same: nothing to do
    EXPECT_TRUE(replaces(side_by_side(1, "Windows"), side_by_side(1, "Ubuntu")));
    EXPECT_FALSE(replaces(side_by_side(1, "Ubuntu"), side_by_side(1, "Windows")));
    EXPECT_FALSE(replaces(SharedLayout{}, side_by_side(1)));  // never edited
}

TEST(SharedLayout, CrossesTheWireUnchanged) {
    const SharedLayout layout = side_by_side(1734567890123);
    EXPECT_EQ(from_wire(to_wire(layout)), layout);
}

TEST(SharedLayout, PlacementsThatAreNotNumbersAreDroppedFromTheWire) {
    v1::LayoutUpdate update = to_wire(side_by_side(1));
    update.mutable_placements(0)->set_x_mm(std::numeric_limits<double>::quiet_NaN());
    EXPECT_EQ(from_wire(update).config.placements.size(), 1u);
}

TEST(LayoutFile, KeepsTheLayoutAndTheKnownMonitors) {
    const LayoutFile file{side_by_side(42, "Ubuntu"), {{"Ubuntu", {small}}, {"Windows", {wide}}}};
    const LayoutFile read = parse_layout_file(layout_file_json(file));
    EXPECT_EQ(read.layout, file.layout);
    EXPECT_EQ(read.known, file.known);
}

TEST(LayoutFile, AnEmptyObjectIsNoLayout) {
    const LayoutFile read = parse_layout_file("{}");
    EXPECT_FALSE(read.layout.edited());
    EXPECT_TRUE(read.layout.config.placements.empty());
    EXPECT_TRUE(read.known.empty());
}

TEST(LayoutFile, SaysWhatIsWrong) {
    const auto message = [](const char* text) {
        try {
            (void)parse_layout_file(text);
        } catch (const std::invalid_argument& error) {
            return std::string(error.what());
        }
        return std::string("accepted");
    };
    EXPECT_EQ(message("nope"), "it is not valid JSON");
    EXPECT_EQ(message(R"({"monitors": {}})"), "\"monitors\" must be a list");
    EXPECT_EQ(message(R"({"monitors": [{"device": "A", "monitor": "B", "x": "1", "y": 2}]})"),
              "\"x\" must be a number");
    EXPECT_EQ(message(R"({"edited_at_ms": -1})"), "\"edited_at_ms\" must be a whole number");
}

TEST(CheckPlacements, AcceptsMonitorsThatTouch) {
    EXPECT_EQ(check_placements(side_by_side(1).config, {{"Windows", {wide}}, {"Ubuntu", {small}}}), std::nullopt);
}

TEST(CheckPlacements, RefusesOverlapsAndMonitorsPlacedTwice) {
    LayoutConfig overlap = side_by_side(1).config;
    overlap.placements[1].at = {500, 0};
    EXPECT_EQ(check_placements(overlap, {{"Windows", {wide}}, {"Ubuntu", {small}}}),
              "The monitors DISPLAY1 and DP-1 overlap. Move one so that they only touch.");

    LayoutConfig twice = side_by_side(1).config;
    twice.placements.push_back(twice.placements[0]);
    EXPECT_EQ(check_placements(twice, {}), "DISPLAY1 of Windows is placed twice.");
}

TEST(CheckPlacements, IgnoresMonitorsItDoesNotKnow) {
    LayoutConfig overlap = side_by_side(1).config;
    overlap.placements[1].at = {500, 0};
    EXPECT_EQ(check_placements(overlap, {{"Windows", {wide}}}), std::nullopt);
}
