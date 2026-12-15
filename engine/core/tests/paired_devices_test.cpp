#include "edgecross/core/paired_devices.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

using namespace edgecross::core;

namespace {

std::string error_of(const std::string& json) {
    try {
        (void)parse_paired_devices(json);
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
    return "no error";
}

}  // namespace

TEST(PairedDevicesTest, SurvivesTheRoundTripThroughTheFile) {
    const std::vector<PairedDevice> devices{
        {"Ubuntu", {1, 2, 3, 250}, ConnectTo{"192.168.1.20", 24850}},
        {"Laptop", {9, 8, 7}, std::nullopt},
        {"Server", {5}, ConnectTo{"fe80::1", 4000}},
    };
    EXPECT_EQ(parse_paired_devices(paired_devices_json(devices)), devices);
}

TEST(PairedDevicesTest, ReadsTheDocumentedFormat) {
    const auto devices = parse_paired_devices(
        R"({"devices": [{"name": "Ubuntu", "certificate": "AQID", "address": "ubuntu.local"}]})");
    ASSERT_EQ(devices.size(), 1u);
    EXPECT_EQ(devices[0].name, "Ubuntu");
    EXPECT_EQ(devices[0].certificate, (Bytes{1, 2, 3}));
    EXPECT_EQ(devices[0].address, (ConnectTo{"ubuntu.local", default_link_port}));
}

TEST(PairedDevicesTest, NamesWhatIsWrong) {
    EXPECT_EQ(error_of("{"), "it is not valid JSON");
    EXPECT_EQ(error_of("[]"), "it needs a list of \"devices\"");
    EXPECT_EQ(error_of(R"({"devices": [{"certificate": "AQID"}]})"), "a device has no \"name\"");
    EXPECT_EQ(error_of(R"({"devices": [{"name": "A", "certificate": "!!"}]})"),
              "the certificate of A is not valid base64");
    EXPECT_EQ(error_of(R"({"devices": [{"name": "A", "certificate": "AQID", "address": "a:b"}]})"),
              "the address of A: the port in the address is not a number");
}

TEST(PairedDevicesTest, PairingAgainReplacesTheOldEntryAndMakesItNewest) {
    std::vector<PairedDevice> devices{{"Ubuntu", {1}, std::nullopt}, {"Laptop", {2}, std::nullopt}};
    add_paired_device(devices, {"Ubuntu PC", {1}, ConnectTo{"10.0.0.2", 24850}});
    ASSERT_EQ(devices.size(), 2u);
    EXPECT_EQ(devices[0].name, "Laptop");
    EXPECT_EQ(devices[1].name, "Ubuntu PC");
}

TEST(PairedDevicesTest, RemovesByIdOnly) {
    std::vector<PairedDevice> devices{{"Ubuntu", {1}, std::nullopt}, {"Laptop", {2}, std::nullopt}};
    const std::string id = device_id({2});
    EXPECT_EQ(id.size(), 16u);
    EXPECT_FALSE(remove_paired_device(devices, "0000000000000000"));
    const auto removed = remove_paired_device(devices, id);
    ASSERT_TRUE(removed);
    EXPECT_EQ(removed->name, "Laptop");
    ASSERT_EQ(devices.size(), 1u);
    EXPECT_EQ(devices[0].name, "Ubuntu");
}

TEST(DeviceAddressTest, FormatsWhatItParses) {
    for (const std::string text : {"pc.local:24850", "10.0.0.2:1", "[fe80::1]:24850"}) {
        EXPECT_EQ(format_device_address(parse_device_address(text)), text);
    }
}

TEST(FollowedAddress, ALocalAddressMovesWithTheDevice) {
    EXPECT_EQ(followed_address({"192.168.1.5", 24850}, "192.168.1.9", 24850), (ConnectTo{"192.168.1.9", 24850}));
    EXPECT_EQ(followed_address({"10.0.0.2", 24850}, "10.0.0.2", 24851), (ConnectTo{"10.0.0.2", 24851}));
    EXPECT_EQ(followed_address({"172.20.0.1", 24850}, "169.254.3.4", 24850), (ConnectTo{"169.254.3.4", 24850}));
}

TEST(FollowedAddress, AnAddressThatDidNotChangeStays) {
    EXPECT_EQ(followed_address({"192.168.1.5", 24850}, "192.168.1.5", 24850), std::nullopt);
}

TEST(FollowedAddress, NamesAndOtherNetworksStay) {
    EXPECT_EQ(followed_address({"ubuntu-desk", 24850}, "192.168.1.9", 24850), std::nullopt);
    EXPECT_EQ(followed_address({"100.101.102.103", 24850}, "192.168.1.9", 24850), std::nullopt);  // Tailscale
    EXPECT_EQ(followed_address({"192.168.1.5", 24850}, "100.101.102.103", 24850), std::nullopt);
    EXPECT_EQ(followed_address({"172.32.0.1", 24850}, "192.168.1.9", 24850), std::nullopt);
    EXPECT_EQ(followed_address({"192.168.1.5", 24850}, "192.168.1.9", 0), std::nullopt);  // does not accept links
    EXPECT_EQ(followed_address({"192.168.1.256", 24850}, "192.168.1.9", 24850), std::nullopt);
    EXPECT_EQ(followed_address({"192.168.1", 24850}, "192.168.1.9", 24850), std::nullopt);
}
