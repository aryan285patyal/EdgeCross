#include "edgecross/ipc/endpoint.hpp"

#include <gtest/gtest.h>

using namespace edgecross::ipc;

// These cases are mirrored in ui/src/main/endpoint.test.ts: the engine and the
// UI must compute exactly the same endpoint.

TEST(Endpoint, KeepsSafeCharacters) {
    EXPECT_EQ(sanitize_user_name(u"Aryan.P_1-x"), "Aryan.P_1-x");
}

TEST(Endpoint, ReplacesUnsafeCharactersWithUnderscore) {
    EXPECT_EQ(sanitize_user_name(u"John Smith\\x"), "John_Smith_x");
}

TEST(Endpoint, ReplacesEachNonAsciiCodeUnit) {
    EXPECT_EQ(sanitize_user_name(u"Jos\u00e9"), "Jos_");
    EXPECT_EQ(sanitize_user_name(u"a\U0001F600b"), "a__b");  // surrogate pair = 2 code units
}

TEST(Endpoint, WindowsPipeName) {
    EXPECT_EQ(windows_endpoint(u"aryan"), R"(\\.\pipe\edgecross-engine-aryan)");
}

TEST(Endpoint, LinuxUsesXdgRuntimeDir) {
    EXPECT_EQ(linux_endpoint("/run/user/1000", 1000), "/run/user/1000/edgecross/engine.sock");
}

TEST(Endpoint, LinuxFallsBackToTmpWithUid) {
    EXPECT_EQ(linux_endpoint("", 1000), "/tmp/edgecross-1000/engine.sock");
}
