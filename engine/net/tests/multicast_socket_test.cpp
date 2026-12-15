#include "edgecross/net/multicast_socket.hpp"

#include <gtest/gtest.h>

#include <chrono>

using edgecross::net::MulticastSocket;
using namespace std::chrono_literals;

namespace {

// A port of its own, so that the test does not disturb mDNS on the machine.
constexpr std::uint16_t test_port = 25353;
const std::string test_group = "239.255.85.53";

std::optional<MulticastSocket::Packet> receive_text(MulticastSocket& socket, const std::string& text) {
    for (int i = 0; i < 20; ++i) {
        auto packet = socket.receive(100ms);
        if (packet && packet->bytes == text) return packet;
    }
    return std::nullopt;
}

}  // namespace

TEST(MulticastSocket, TwoSocketsOnOnePortBothHearTheGroup) {
    MulticastSocket first(test_group, test_port);
    MulticastSocket second(test_group, test_port);

    first.send("hello");

    const auto heard = receive_text(second, "hello");
    ASSERT_TRUE(heard.has_value()) << "no multicast on this machine?";
    EXPECT_FALSE(heard->from.empty());
    EXPECT_TRUE(receive_text(first, "hello").has_value());  // its own, as other programs would
}

TEST(MulticastSocket, ReceiveReturnsNothingAfterTheTimeout) {
    MulticastSocket socket(test_group, test_port + 1);
    const auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(socket.receive(50ms).has_value());
    EXPECT_GE(std::chrono::steady_clock::now() - start, 40ms);
}

TEST(MulticastSocket, AWrongGroupIsRefused) {
    EXPECT_THROW(MulticastSocket("not an address", test_port), std::invalid_argument);
}
