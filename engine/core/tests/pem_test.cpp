#include "edgecross/core/pem.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

using namespace edgecross::core;
using Bytes = std::vector<std::uint8_t>;

namespace {

std::string pem(const std::string& base64) {
    return "-----BEGIN CERTIFICATE-----\n" + base64 + "\n-----END CERTIFICATE-----\n";
}

}  // namespace

TEST(CertificateFromPem, DecodesEveryPaddingLength) {
    EXPECT_EQ(certificate_from_pem(pem("TWFu")), (Bytes{'M', 'a', 'n'}));
    EXPECT_EQ(certificate_from_pem(pem("TWE=")), (Bytes{'M', 'a'}));
    EXPECT_EQ(certificate_from_pem(pem("TQ==")), (Bytes{'M'}));
    EXPECT_EQ(certificate_from_pem(pem("+/8A")), (Bytes{0xFB, 0xFF, 0x00}));
}

TEST(CertificateFromPem, IgnoresLineBreaksAndTextAround) {
    EXPECT_EQ(certificate_from_pem("subject=/CN=x\n" + pem("TW\r\nFu") + "more"), (Bytes{'M', 'a', 'n'}));
}

TEST(CertificateFromPem, UsesTheFirstCertificate) {
    EXPECT_EQ(certificate_from_pem(pem("TWFu") + pem("TQ==")), (Bytes{'M', 'a', 'n'}));
}

TEST(CertificateFromPem, RejectsTextWithoutAReadableCertificate) {
    EXPECT_THROW((void)certificate_from_pem(""), std::invalid_argument);
    EXPECT_THROW((void)certificate_from_pem(pem("")), std::invalid_argument);
    EXPECT_THROW((void)certificate_from_pem(pem("TW*u")), std::invalid_argument);
    EXPECT_THROW((void)certificate_from_pem(pem("TWF")), std::invalid_argument);
    EXPECT_THROW((void)certificate_from_pem(pem("TQ==TWFu")), std::invalid_argument);
    EXPECT_THROW((void)certificate_from_pem("-----BEGIN CERTIFICATE-----\nTWFu"), std::invalid_argument);
    EXPECT_THROW((void)certificate_from_pem("-----BEGIN PRIVATE KEY-----\nTWFu\n-----END PRIVATE KEY-----"),
                 std::invalid_argument);
}
