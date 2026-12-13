#include "edgecross/core/link_config.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

using namespace edgecross::core;

namespace {

const std::filesystem::path folder = "some/folder";

std::string config_with(const std::string& role) {
    return R"({"device_name": "Desk", "certificate": "device.crt", "private_key": "device.key",
               "peer_certificate": "peer.crt", )" + role + "}";
}

std::string error_of(const std::string& json) {
    try {
        (void)parse_link_config(json, folder);
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
    return "(no error)";
}

}  // namespace

TEST(LinkConfig, ReadsTheConnectingSide) {
    const LinkConfig config = parse_link_config(config_with(R"("connect": "192.168.1.20:5000")"), folder);
    EXPECT_EQ(std::get<ConnectTo>(config.role), (ConnectTo{"192.168.1.20", 5000}));
    EXPECT_EQ(config.device_name, "Desk");
    EXPECT_EQ(config.certificate, folder / "device.crt");
    EXPECT_EQ(config.private_key, folder / "device.key");
    EXPECT_EQ(config.peer_certificate, folder / "peer.crt");
}

TEST(LinkConfig, ReadsTheListeningSide) {
    EXPECT_EQ(std::get<ListenOn>(parse_link_config(config_with(R"("listen": 5000)"), folder).role),
              (ListenOn{5000}));
}

TEST(LinkConfig, AddressForms) {
    const auto connect_to = [](const std::string& address) {
        return std::get<ConnectTo>(parse_link_config(config_with("\"connect\": \"" + address + "\""), folder).role);
    };
    EXPECT_EQ(connect_to("ubuntu.local"), (ConnectTo{"ubuntu.local", default_link_port}));
    EXPECT_EQ(connect_to("[fe80::1]:5000"), (ConnectTo{"fe80::1", 5000}));
    EXPECT_EQ(connect_to("[fe80::1]"), (ConnectTo{"fe80::1", default_link_port}));
    EXPECT_EQ(connect_to("fe80::1"), (ConnectTo{"fe80::1", default_link_port}));
}

TEST(LinkConfig, KeepsAbsolutePaths) {
    const auto absolute = std::filesystem::absolute("elsewhere/device.crt");
    const std::string json = R"({"device_name": "Desk", "certificate": ")" + absolute.generic_string() +
                             R"(", "private_key": "k", "peer_certificate": "p", "listen": 1})";
    EXPECT_EQ(parse_link_config(json, folder).certificate, absolute);
}

TEST(LinkConfig, ErrorsNameTheProblem) {
    EXPECT_NE(error_of("{").find("not valid JSON"), std::string::npos);
    EXPECT_NE(error_of("[]").find("object"), std::string::npos);
    EXPECT_NE(error_of(R"({"listen": 1})").find("device_name"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("other": 1)")).find("\"connect\" or \"listen\""), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("listen": 1, "connect": "a")")).find("\"connect\" or \"listen\""),
              std::string::npos);
    EXPECT_NE(error_of(config_with(R"("listen": 70000)")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("listen": "x")")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": "host:0")")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": "host:12x")")).find("port"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": ":5000")")).find("connect"), std::string::npos);
    EXPECT_NE(error_of(config_with(R"("connect": "[fe80::1")")).find("connect"), std::string::npos);
}
