#include "edgecross/core/tray.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace edgecross::core;
using Phase = LinkState::Phase;

namespace {

const TrayItem* find(const TrayView& view, TrayAction action) {
    const auto item = std::ranges::find(view.items, std::optional(action), &TrayItem::action);
    return item == view.items.end() ? nullptr : &*item;
}

const std::optional<Problem> stopped = problem_here(ProblemKind::remote_control_stopped, "Windows");

bool has_pixel(const Image& image, std::uint32_t color) { return std::ranges::count(image.pixels, color) > 0; }

}  // namespace

TEST(TrayView, SaysHowTheLinkIsDoing) {
    EXPECT_EQ(tray_view({}).status, "Not set up yet");
    EXPECT_EQ(tray_view({true, {}, {}, ""}).status, "Not connected");
    EXPECT_EQ(tray_view({true, {Phase::connected, "Ubuntu", false}, {}, ""}).status, "Connected to Ubuntu");
    EXPECT_EQ(tray_view({true, {Phase::controlling, "Ubuntu", false}, {}, ""}).status, "Controlling Ubuntu");
    EXPECT_EQ(tray_view({true, {Phase::controlled, "Windows", false}, {}, ""}).status, "Controlled by Windows");
    EXPECT_EQ(tray_view({true, {}, stopped, ""}).status, "Remote control was stopped");
    EXPECT_EQ(tray_view({}).items.front(), (TrayItem{"Not set up yet", std::nullopt, false, {}}));
}

TEST(TrayView, TheIconFollowsTheStatus) {
    EXPECT_EQ(tray_view({}).icon, TrayIcon::disconnected);
    EXPECT_EQ(tray_view({true, {}, {}, ""}).icon, TrayIcon::disconnected);
    EXPECT_EQ(tray_view({true, {Phase::connected, "Ubuntu", false}, {}, ""}).icon, TrayIcon::connected);
    EXPECT_EQ(tray_view({true, {Phase::controlled, "Windows", false}, {}, ""}).icon, TrayIcon::connected);
    EXPECT_EQ(tray_view({true, {}, stopped, ""}).icon, TrayIcon::problem);
}

TEST(TrayView, TheLockCanBeChangedWhileConnected) {
    const auto lock_item = [](const LinkState& link) { return tray_view({true, link, {}, ""}).items[2]; };
    const std::string text = "Keep the cursor on this screen";
    EXPECT_EQ(lock_item({Phase::connected, "Ubuntu", false}), (TrayItem{text, TrayAction::lock, true, false}));
    EXPECT_EQ(lock_item({Phase::controlled, "Windows", true}), (TrayItem{text, TrayAction::unlock, true, true}));
    EXPECT_FALSE(lock_item({Phase::disconnected, "", true}).enabled);
    // An older version on the other device never says whether it is locked.
    EXPECT_FALSE(lock_item({Phase::connected, "Windows", std::nullopt}).enabled);
}

TEST(TrayView, SettingsAndQuitAreAlwaysThere) {
    EngineStatus status;
    for (const auto& problem : {std::optional<Problem>(), stopped}) {
        status.problem = problem;
        EXPECT_TRUE(find(tray_view(status), TrayAction::open_settings)->enabled);
        EXPECT_TRUE(find(tray_view(status), TrayAction::quit)->enabled);
    }
}

TEST(TrayView, OnlyAProblemOffersToTryAgain) {
    EXPECT_EQ(find(tray_view({true, {}, {}, ""}), TrayAction::try_again), nullptr);
    EXPECT_EQ(find(tray_view({true, {}, {}, ""}), TrayAction::show_problem), nullptr);
    const TrayView view = tray_view({true, {}, stopped, ""});
    EXPECT_EQ(*find(view, TrayAction::try_again), (TrayItem{"Start again", TrayAction::try_again, true, {}}));
    EXPECT_NE(find(view, TrayAction::show_problem), nullptr);
}

TEST(TrayView, OffersTheFixOfTheOtherDevice) {
    const TrayView view = tray_view({true, {}, problem_there(ProblemKind::remote_control_denied, "Ubuntu"), ""});
    EXPECT_EQ(view.status, "Ubuntu did not allow remote control");
    EXPECT_EQ(*find(view, TrayAction::ask_other_device),
              (TrayItem{"Ask Ubuntu again", TrayAction::ask_other_device, true, {}}));
    EXPECT_EQ(find(view, TrayAction::try_again), nullptr);
}

TEST(TrayView, ALinkIsOpenedFromTheDetails) {
    const TrayView view = tray_view({true, {}, problem_here(ProblemKind::update_this_device, "Ubuntu"), ""});
    EXPECT_NE(find(view, TrayAction::show_problem), nullptr);
    EXPECT_EQ(find(view, TrayAction::try_again), nullptr);
    EXPECT_EQ(find(view, TrayAction::ask_other_device), nullptr);
}

TEST(Notification, OnlyForAnotherProblem) {
    const auto lost = std::optional(problem_here(ProblemKind::connection_lost, "Ubuntu"));
    EXPECT_FALSE(deserves_notification(std::nullopt, std::nullopt));
    EXPECT_TRUE(deserves_notification(std::nullopt, lost));
    EXPECT_FALSE(deserves_notification(lost, lost));
    EXPECT_TRUE(deserves_notification(lost, stopped));
    EXPECT_FALSE(deserves_notification(lost, std::nullopt));
    // The same problem, but on the other device now.
    EXPECT_TRUE(deserves_notification(stopped, problem_there(ProblemKind::remote_control_stopped, "Ubuntu")));
}

TEST(TrayView, ShowsANotice) {
    const TrayView view = tray_view({true, {}, {}, "Cannot open the settings"});
    EXPECT_EQ(view.status, "Not connected");
    EXPECT_EQ(view.items[1], (TrayItem{"Cannot open the settings", std::nullopt, false, {}}));
}

TEST(TrayIconImage, HasTheRequestedSizeAndATransparentBackground) {
    for (const int size : {16, 22, 24, 32, 64}) {
        const Image image = draw_tray_icon(TrayIcon::connected, size, true);
        EXPECT_EQ(image.size, size);
        EXPECT_EQ(image.pixels.size(), static_cast<std::size_t>(size * size));
        EXPECT_EQ(image.at(0, 0), 0U);
        EXPECT_EQ(image.at(size * 11 / 16, size / 2) >> 24, 0U);  // inside the right screen
    }
}

TEST(TrayIconImage, CanBeSeenOnBothBackgrounds) {
    EXPECT_TRUE(has_pixel(draw_tray_icon(TrayIcon::connected, 32, true), 0xFFFFFFFF));
    EXPECT_FALSE(has_pixel(draw_tray_icon(TrayIcon::connected, 32, false), 0xFFFFFFFF));
    EXPECT_TRUE(has_pixel(draw_tray_icon(TrayIcon::connected, 32, false), 0xFF1B1E25));
}

TEST(TrayIconImage, EveryStatusLooksDifferent) {
    const auto connected = draw_tray_icon(TrayIcon::connected, 16, true).pixels;
    const auto disconnected = draw_tray_icon(TrayIcon::disconnected, 16, true).pixels;
    const auto problem = draw_tray_icon(TrayIcon::problem, 16, true).pixels;
    EXPECT_NE(connected, disconnected);
    EXPECT_NE(connected, problem);
    EXPECT_NE(disconnected, problem);
}
