#include "edgecross/platform/autostart.hpp"

#include <gtest/gtest.h>
#include <stdlib.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "glib_helpers.hpp"

namespace fs = std::filesystem;
using edgecross::platform::Autostart;
using edgecross::platform::GLibPtr;

namespace {

class AutostartTest : public ::testing::Test {
protected:
    AutostartTest() {
        std::string name = (fs::temp_directory_path() / "edgecross-autostart-XXXXXX").string();
        directory = ::mkdtemp(name.data());
    }
    ~AutostartTest() override { fs::remove_all(directory); }

    [[nodiscard]] fs::path folder() const { return directory / "autostart"; }  // does not exist at first
    [[nodiscard]] fs::path file() const { return folder() / "edgecross-engine.desktop"; }

    // The program and arguments in the desktop file.
    [[nodiscard]] std::vector<std::string> command() const {
        const GLibPtr<GKeyFile> desktop_file(g_key_file_new());
        g_key_file_load_from_file(desktop_file.get(), file().c_str(), G_KEY_FILE_NONE, nullptr);
        const GLibPtr<gchar> exec(g_key_file_get_string(desktop_file.get(), "Desktop Entry", "Exec", nullptr));
        gint count = 0;
        gchar** words = nullptr;
        if (exec == nullptr || !g_shell_parse_argv(exec.get(), &count, &words, nullptr)) return {};
        std::vector<std::string> result(words, words + count);
        g_strfreev(words);
        return result;
    }

    fs::path directory;
};

using Command = std::vector<std::string>;

}  // namespace

TEST_F(AutostartTest, IsOffAtFirst) { EXPECT_FALSE(Autostart(folder()).enabled()); }

TEST_F(AutostartTest, StartsTheProgramAlsoFromAFolderWithOddCharacters) {
    const Autostart autostart(folder());
    autostart.enable("/opt/edgecross/engine");
    EXPECT_TRUE(autostart.enabled());
    EXPECT_EQ(command(), Command{"/opt/edgecross/engine"});
    autostart.enable(R"(/home/me/my $HOME "apps" \ 100%/engine)");
    EXPECT_EQ(command(), Command{R"(/home/me/my $HOME "apps" \ 100%%/engine)"});  // a desktop reads %% as %
}

TEST_F(AutostartTest, CanBeTurnedOffAndOffAgain) {
    const Autostart autostart(folder());
    autostart.enable("/opt/edgecross/engine");
    autostart.disable();
    EXPECT_FALSE(autostart.enabled());
    EXPECT_NO_THROW(autostart.disable());
}

TEST_F(AutostartTest, NoticesWhenTheDesktopTurnedItOff) {
    const Autostart autostart(folder());
    for (const char* line : {"Hidden=true", "X-GNOME-Autostart-enabled=false"}) {
        autostart.enable("/opt/edgecross/engine");
        std::ofstream(file(), std::ios::app) << line << '\n';
        EXPECT_FALSE(autostart.enabled()) << line;
    }
}
