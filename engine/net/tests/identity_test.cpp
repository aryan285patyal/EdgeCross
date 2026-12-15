#include "edgecross/net/identity.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace edgecross::net;
namespace fs = std::filesystem;

namespace {

class IdentityTest : public ::testing::Test {
protected:
    IdentityTest() : folder(fs::temp_directory_path() / ("edgecross-identity-" + std::to_string(std::random_device{}()))) {}
    ~IdentityTest() override { fs::remove_all(folder); }
    const fs::path folder;
};

}  // namespace

TEST_F(IdentityTest, IsMadeOnceAndThenKept) {
    const Identity first = load_or_create_identity(folder / "settings");
    EXPECT_TRUE(fs::exists(first.certificate));
    EXPECT_TRUE(fs::exists(first.private_key));
    EXPECT_FALSE(first.certificate_der.empty());
    const Identity second = load_or_create_identity(folder / "settings");
    EXPECT_EQ(second.certificate_der, first.certificate_der);
}

TEST_F(IdentityTest, EveryDeviceGetsItsOwn) {
    EXPECT_NE(load_or_create_identity(folder / "a").certificate_der,
              load_or_create_identity(folder / "b").certificate_der);
}

TEST_F(IdentityTest, OnlyTheUserCanReadTheKey) {
    const Identity identity = load_or_create_identity(folder);
#ifndef _WIN32
    EXPECT_EQ(fs::status(identity.private_key).permissions() & (fs::perms::group_all | fs::perms::others_all),
              fs::perms::none);
#endif
    std::ifstream key(identity.private_key);
    std::string first_line;
    std::getline(key, first_line);
    EXPECT_EQ(first_line, "-----BEGIN PRIVATE KEY-----");
}

TEST_F(IdentityTest, AMissingKeyMakesANewIdentity) {
    const Identity first = load_or_create_identity(folder);
    fs::remove(first.private_key);
    EXPECT_NE(load_or_create_identity(folder).certificate_der, first.certificate_der);
}

TEST_F(IdentityTest, ABrokenCertificateSaysWhatToDo) {
    const Identity first = load_or_create_identity(folder);
    std::ofstream(first.certificate) << "garbage";
    try {
        (void)load_or_create_identity(folder);
        FAIL() << "no error";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("Delete it and device.key"), std::string::npos);
    }
}
