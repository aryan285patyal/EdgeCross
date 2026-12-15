#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::net {

// A UDP socket in an IPv4 multicast group, on every network interface that
// can multicast, for mDNS (docs/discovery.md). Other programs may use the
// same port at the same time, as mDNS needs.
class MulticastSocket {
public:
    // Throws std::runtime_error with a message for the user.
    MulticastSocket(const std::string& group, std::uint16_t port);
    ~MulticastSocket();

    MulticastSocket(const MulticastSocket&) = delete;
    MulticastSocket& operator=(const MulticastSocket&) = delete;

    // Sends to the group on every interface. Failures are ignored: a network
    // can come and go.
    void send(std::string_view bytes);

    struct Packet {
        std::string bytes;
        std::string from;  // the sender's IPv4 address
    };
    // Waits up to `timeout` for a packet.
    std::optional<Packet> receive(std::chrono::milliseconds timeout);

    // Joins the group on interfaces that appeared since. Cheap to call now
    // and then.
    void refresh_interfaces();

private:
    std::uintptr_t socket_;
    std::uint32_t group_;  // network byte order
    std::uint16_t port_;
    std::vector<std::uint32_t> interfaces_;  // their addresses, network byte order
};

}  // namespace edgecross::net
