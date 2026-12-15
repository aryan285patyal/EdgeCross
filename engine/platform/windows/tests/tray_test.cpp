#include "edgecross/platform/tray.hpp"

#include <gtest/gtest.h>
#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <optional>

using namespace edgecross;

namespace {

// Of this process only: the developer's own engine may be running too.
HWND tray_window() {
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"EdgeCrossTray", nullptr)) != nullptr) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) break;
    }
    return window;
}

}  // namespace

// Only what works without a task bar, as on a CI machine. How the icon and the
// menu look is checked by hand (docs/background-engine.md).
TEST(WindowsTray, EndsCleanlyAndCanStartAgain) {
    for (int i = 0; i < 2; ++i) {
        const auto tray = platform::make_tray([](core::TrayAction) {}, [] {});
        for (const bool locked : {false, true}) {
            const core::LinkState link{core::LinkState::Phase::connected, "Ubuntu", locked};
            tray->show(core::tray_view({true, link, std::nullopt, ""}));
        }
    }
    EXPECT_EQ(tray_window(), nullptr);
}

TEST(WindowsTray, TellsWhenTheSessionEnds) {
    std::atomic<int> ended{0};
    const auto tray = platform::make_tray([](core::TrayAction) {}, [&] { ++ended; });
    ASSERT_NE(tray_window(), nullptr);
    EXPECT_NE(SendMessageW(tray_window(), WM_QUERYENDSESSION, 0, 0), 0);  // never prevents it
    SendMessageW(tray_window(), WM_ENDSESSION, FALSE, 0);                 // another program prevented it
    EXPECT_EQ(ended, 0);
    SendMessageW(tray_window(), WM_ENDSESSION, TRUE, 0);
    EXPECT_EQ(ended, 1);
}

TEST(WindowsTray, QuitsWhenAnotherProgramClosesIt) {
    std::atomic<int> quits{0};
    const auto tray = platform::make_tray(
        [&](core::TrayAction action) { quits += action == core::TrayAction::quit ? 1 : 100; }, [] {});
    SendMessageW(tray_window(), WM_CLOSE, 0, 0);
    EXPECT_EQ(quits, 1);
    EXPECT_NE(tray_window(), nullptr);  // until the engine has ended
}

TEST(WindowsTray, AClickOnTheIconOpensTheSettings) {
    std::atomic<int> opened{0};
    const auto tray = platform::make_tray(
        [&](core::TrayAction action) { opened += action == core::TrayAction::open_settings ? 1 : 100; }, [] {});
    SendMessageW(tray_window(), WM_APP + 1, 0, MAKELPARAM(NIN_SELECT, 1));
    EXPECT_EQ(opened, 1);
}
