#include "edgecross/platform/restore_token_file.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using edgecross::platform::RestoreTokenFile;

namespace {

class RestoreTokenFileTest : public ::testing::Test {
protected:
    RestoreTokenFileTest()
        : root_(fs::temp_directory_path() /
                ("edgecross-token-test-" + std::to_string(::getpid()) + "-" +
                 ::testing::UnitTest::GetInstance()->current_test_info()->name())) {}
    ~RestoreTokenFileTest() override {
        std::error_code ignored;
        fs::remove_all(root_, ignored);
    }
    fs::path token_path() const { return root_ / "edgecross" / "remote-desktop.token"; }

    fs::path root_;
};

}  // namespace

TEST(RestoreTokenPath, UsesXdgStateHome) {
    EXPECT_EQ(RestoreTokenFile::default_path("/state", "/home/me"),
              fs::path("/state/edgecross/remote-desktop.token"));
}

TEST(RestoreTokenPath, FallsBackToHomeLocalState) {
    EXPECT_EQ(RestoreTokenFile::default_path(nullptr, "/home/me"),
              fs::path("/home/me/.local/state/edgecross/remote-desktop.token"));
    EXPECT_EQ(RestoreTokenFile::default_path("", "/home/me"),
              fs::path("/home/me/.local/state/edgecross/remote-desktop.token"));
}

TEST(RestoreTokenPath, NeedsSomeBaseDirectory) {
    EXPECT_THROW((void)RestoreTokenFile::default_path(nullptr, nullptr), std::runtime_error);
}

TEST_F(RestoreTokenFileTest, MissingFileMeansNoToken) {
    EXPECT_EQ(RestoreTokenFile(token_path()).load(), std::nullopt);
}

TEST_F(RestoreTokenFileTest, SavedTokenLoadsBack) {
    RestoreTokenFile file(token_path());
    file.save("abc-123");
    EXPECT_EQ(file.load(), "abc-123");
}

TEST_F(RestoreTokenFileTest, SaveReplacesTheOldToken) {
    RestoreTokenFile file(token_path());
    file.save("first");
    file.save("second");
    EXPECT_EQ(file.load(), "second");
    EXPECT_FALSE(fs::exists(token_path().string() + ".tmp"));
}

TEST_F(RestoreTokenFileTest, OnlyTheOwnerCanReadIt) {
    RestoreTokenFile file(token_path());
    file.save("secret");
    EXPECT_EQ(fs::status(token_path()).permissions() & fs::perms::all,
              fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_EQ(fs::status(token_path().parent_path()).permissions() & fs::perms::all,
              fs::perms::owner_all);
}

TEST_F(RestoreTokenFileTest, IgnoresSurroundingWhitespace) {
    fs::create_directories(token_path().parent_path());
    std::ofstream(token_path()) << "  token-with-spaces \n\n";
    EXPECT_EQ(RestoreTokenFile(token_path()).load(), "token-with-spaces");
}

TEST_F(RestoreTokenFileTest, EmptyFileMeansNoToken) {
    fs::create_directories(token_path().parent_path());
    std::ofstream(token_path()) << "\n";
    EXPECT_EQ(RestoreTokenFile(token_path()).load(), std::nullopt);
}

TEST_F(RestoreTokenFileTest, SavingAnEmptyTokenDeletesTheFile) {
    RestoreTokenFile file(token_path());
    file.save("abc");
    file.save("");
    EXPECT_FALSE(fs::exists(token_path()));
    EXPECT_EQ(file.load(), std::nullopt);
}
