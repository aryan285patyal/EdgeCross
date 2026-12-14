#include "edgecross/platform/autostart.hpp"

#include <gtest/gtest.h>
#include <windows.h>

#include <string>

using edgecross::platform::Autostart;

namespace {

class AutostartTest : public ::testing::Test {
protected:
    ~AutostartTest() override { RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str()); }

    std::wstring command() const {
        wchar_t text[512] = L"";
        DWORD size = sizeof(text);
        RegGetValueW(HKEY_CURRENT_USER, (key + L"\\Run").c_str(), L"EdgeCross", RRF_RT_REG_SZ, nullptr, text, &size);
        return text;
    }

    const std::wstring key = LR"(Software\EdgeCross-Test-)" + std::to_wstring(GetCurrentProcessId());
    const Autostart autostart{key + L"\\Run", key + L"\\Approved"};
};

}  // namespace

TEST_F(AutostartTest, IsOffAtFirst) { EXPECT_FALSE(autostart.enabled()); }

TEST_F(AutostartTest, StartsTheProgramAlsoFromAFolderWithSpaces) {
    autostart.enable(LR"(C:\Program Files\EdgeCross\engine.exe)");
    EXPECT_TRUE(autostart.enabled());
    EXPECT_EQ(command(), LR"("C:\Program Files\EdgeCross\engine.exe")");
    autostart.enable(LR"(D:\engine.exe)");
    EXPECT_EQ(command(), LR"("D:\engine.exe")");
}

TEST_F(AutostartTest, CanBeTurnedOffAndOffAgain) {
    autostart.enable(LR"(D:\engine.exe)");
    autostart.disable();
    EXPECT_FALSE(autostart.enabled());
    EXPECT_NO_THROW(autostart.disable());
}

TEST_F(AutostartTest, NoticesTaskManagersSwitchAndCanTurnItOnAgain) {
    autostart.enable(LR"(D:\engine.exe)");
    const auto task_manager_sets = [&](BYTE first) {
        const BYTE value[12]{first};
        RegSetKeyValueW(HKEY_CURRENT_USER, (key + L"\\Approved").c_str(), L"EdgeCross", REG_BINARY, value,
                        sizeof(value));
    };
    task_manager_sets(2);
    EXPECT_TRUE(autostart.enabled());
    task_manager_sets(3);
    EXPECT_FALSE(autostart.enabled());
    autostart.enable(LR"(D:\engine.exe)");
    EXPECT_TRUE(autostart.enabled());
}
