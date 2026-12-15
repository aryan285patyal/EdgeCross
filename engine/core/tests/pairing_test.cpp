#include "edgecross/core/pairing.hpp"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

using namespace edgecross;
using namespace edgecross::core;

namespace {

class Pipe : public LinkTransport {
public:
    bool send_stream(std::string bytes) override {
        sent += bytes;
        return true;
    }
    bool send_datagram(std::string) override { return false; }
    std::string take() { return std::exchange(sent, {}); }
    std::string sent;
};

const Bytes windows_certificate{1, 1, 1, 1};
const Bytes ubuntu_certificate{2, 2, 2, 2};
const Bytes stranger_certificate{3, 3, 3, 3};

struct Device {
    Device(PairingRole role, std::uint32_t code, std::string name, Bytes own, Bytes seen)
        : session(role, code, {std::move(name), "0.3.0"}, std::move(own), std::move(seen), pipe) {}
    Pipe pipe;
    PairingSession session;
    std::optional<LinkError> error;
};

// Delivers everything until both are quiet or one fails. Returns the number
// of deliveries.
int exchange(Device& a, Device& b) {
    a.session.start();
    b.session.start();
    int deliveries = 0;
    while (!a.error && !b.error) {
        std::string to_b = a.pipe.take();
        std::string to_a = b.pipe.take();
        if (to_a.empty() && to_b.empty()) break;
        if (!to_b.empty()) b.error = b.session.on_stream_bytes(to_b);
        if (!to_a.empty() && !b.error) a.error = a.session.on_stream_bytes(to_a);
        ++deliveries;
    }
    return deliveries;
}

}  // namespace

TEST(PairingCodeTest, HasSixDigits) {
    for (int i = 0; i < 100; ++i) EXPECT_LT(new_pairing_code(), pairing_code_limit);
    EXPECT_EQ(format_pairing_code(42), "000 042");
    EXPECT_EQ(format_pairing_code(123456), "123 456");
}

TEST(PairingCodeTest, ReadsWhatPeopleType) {
    EXPECT_EQ(parse_pairing_code("123456"), 123456u);
    EXPECT_EQ(parse_pairing_code("123 456"), 123456u);
    EXPECT_EQ(parse_pairing_code("000-042"), 42u);
    EXPECT_FALSE(parse_pairing_code("12345"));
    EXPECT_FALSE(parse_pairing_code("1234567"));
    EXPECT_FALSE(parse_pairing_code("12345a"));
    EXPECT_FALSE(parse_pairing_code(""));
}

TEST(PairingTest, TheSameCodePairsBothDevices) {
    Device ubuntu(PairingRole::shows_code, 654321, "Ubuntu", ubuntu_certificate, windows_certificate);
    Device windows(PairingRole::enters_code, 654321, "Windows", windows_certificate, ubuntu_certificate);
    exchange(ubuntu, windows);
    EXPECT_FALSE(ubuntu.error);
    EXPECT_FALSE(windows.error);
    EXPECT_TRUE(ubuntu.session.paired());
    EXPECT_TRUE(windows.session.paired());
    EXPECT_EQ(ubuntu.session.peer_name(), "Windows");
    EXPECT_EQ(windows.session.peer_name(), "Ubuntu");
    EXPECT_EQ(ubuntu.session.peer_certificate(), windows_certificate);
}

TEST(PairingTest, EveryBitOfTheCodeCounts) {
    for (int bit = 0; bit < pairing_rounds; ++bit) {
        const std::uint32_t code = 0b1010'1010'1010'1010'1010;
        Device ubuntu(PairingRole::shows_code, code, "Ubuntu", ubuntu_certificate, windows_certificate);
        Device windows(PairingRole::enters_code, code ^ (1u << bit), "Windows", windows_certificate,
                       ubuntu_certificate);
        exchange(ubuntu, windows);
        EXPECT_FALSE(ubuntu.session.paired()) << bit;
        EXPECT_FALSE(windows.session.paired()) << bit;
        // The device that shows the code checks first, so it notices.
        ASSERT_TRUE(ubuntu.error) << bit;
        EXPECT_EQ(ubuntu.error->reason, CloseReason::wrong_code);
        EXPECT_EQ(ubuntu.error->peer, "Windows");
    }
}

TEST(PairingTest, ADeviceInBetweenIsNoticedEvenWithTheRightCode) {
    // Each device sees the stranger's certificate instead of the other's.
    Device ubuntu(PairingRole::shows_code, 111111, "Ubuntu", ubuntu_certificate, stranger_certificate);
    Device windows(PairingRole::enters_code, 111111, "Windows", windows_certificate, stranger_certificate);
    exchange(ubuntu, windows);
    EXPECT_FALSE(ubuntu.session.paired());
    EXPECT_FALSE(windows.session.paired());
    ASSERT_TRUE(ubuntu.error);
    EXPECT_EQ(ubuntu.error->reason, CloseReason::wrong_code);
}

TEST(PairingTest, NeverSendsTheCode) {
    // A code whose digits would show up in the bytes if they were sent.
    Device ubuntu(PairingRole::shows_code, 987654, "Ubuntu", ubuntu_certificate, windows_certificate);
    Device windows(PairingRole::enters_code, 987654, "Windows", windows_certificate, ubuntu_certificate);
    ubuntu.session.start();
    windows.session.start();
    std::string everything;
    for (int i = 0; i < 200; ++i) {
        const std::string to_ubuntu = windows.pipe.take();
        const std::string to_windows = ubuntu.pipe.take();
        everything += to_ubuntu + to_windows;
        if (!to_ubuntu.empty()) {
            ASSERT_FALSE(ubuntu.session.on_stream_bytes(to_ubuntu));
        }
        if (!to_windows.empty()) {
            ASSERT_FALSE(windows.session.on_stream_bytes(to_windows));
        }
    }
    EXPECT_TRUE(windows.session.paired());
    EXPECT_EQ(everything.find("987654"), std::string::npos);
    EXPECT_EQ(everything.find("987 654"), std::string::npos);
}

TEST(PairingTest, DifferentVersionsSayWhichDeviceToUpdate) {
    Pipe pipe;
    PairingSession ubuntu(PairingRole::shows_code, 1, {"Ubuntu", "0.3.0"}, ubuntu_certificate,
                          windows_certificate, pipe);
    ubuntu.start();
    v1::PairMessage hello;
    hello.mutable_hello()->set_pairing_version(pairing_protocol_version + 1);
    hello.mutable_hello()->set_app_version("0.9.0");
    hello.mutable_hello()->set_device_name("Windows");
    const auto error = ubuntu.on_stream_bytes(encode_frame(hello.SerializeAsString()));
    ASSERT_TRUE(error);
    EXPECT_EQ(error->reason, CloseReason::peer_too_new);
    EXPECT_NE(error->message.find("Update EdgeCross on this device"), std::string::npos);
    EXPECT_EQ(error->peer, "Windows");
}

TEST(PairingTest, RefusesMessagesOutOfOrder) {
    Pipe pipe;
    PairingSession ubuntu(PairingRole::shows_code, 1, {"Ubuntu", "0.3.0"}, ubuntu_certificate,
                          windows_certificate, pipe);
    ubuntu.start();
    v1::PairMessage done;
    done.mutable_done();
    const auto error = ubuntu.on_stream_bytes(encode_frame(done.SerializeAsString()));
    ASSERT_TRUE(error);
    EXPECT_EQ(error->reason, CloseReason::protocol_error);
    EXPECT_FALSE(ubuntu.paired());
}

TEST(PairingTest, RefusesABrokenCommitment) {
    Pipe pipe;
    PairingSession ubuntu(PairingRole::shows_code, 1, {"Ubuntu", "0.3.0"}, ubuntu_certificate,
                          windows_certificate, pipe);
    ubuntu.start();
    v1::PairMessage hello;
    hello.mutable_hello()->set_pairing_version(pairing_protocol_version);
    v1::PairMessage commit;
    commit.mutable_commit()->set_commitment("short");
    ASSERT_FALSE(ubuntu.on_stream_bytes(encode_frame(hello.SerializeAsString())));
    const auto error = ubuntu.on_stream_bytes(encode_frame(commit.SerializeAsString()));
    ASSERT_TRUE(error);
    EXPECT_EQ(error->reason, CloseReason::protocol_error);
}
