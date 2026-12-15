#include "edgecross/core/crypto.hpp"

#include <gtest/gtest.h>

#include <string>

using namespace edgecross::core;

namespace {

Bytes bytes_of(const std::string& text) { return {text.begin(), text.end()}; }

}  // namespace

TEST(CryptoTest, Sha256MatchesTheStandardTestVector) {
    EXPECT_EQ(to_hex(sha256(bytes_of("abc"))),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(CryptoTest, HmacMatchesRfc4231) {  // test case 2
    EXPECT_EQ(to_hex(hmac_sha256(bytes_of("Jefe"), bytes_of("what do ya want for nothing?"))),
              "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
}

TEST(CryptoTest, RandomBytesDiffer) {
    const Bytes a = random_bytes(16);
    EXPECT_EQ(a.size(), 16u);
    EXPECT_NE(a, random_bytes(16));
}

TEST(CryptoTest, ComparesWholeValues) {
    EXPECT_TRUE(equal_in_constant_time(bytes_of("same"), bytes_of("same")));
    EXPECT_FALSE(equal_in_constant_time(bytes_of("same"), bytes_of("sane")));
    EXPECT_FALSE(equal_in_constant_time(bytes_of("same"), bytes_of("sam")));
}
