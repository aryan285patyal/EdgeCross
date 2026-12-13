#pragma once

#include <atomic>
#include <cstdint>
#include <thread>

namespace edgecross::net::testing {

// A UDP port nobody is using right now.
std::uint16_t free_udp_port();

// Stands between two devices and passes their packets on, until the test
// "pulls the cable" with cut().
class UdpRelay {
public:
    explicit UdpRelay(std::uint16_t server_port);
    ~UdpRelay();
    UdpRelay(const UdpRelay&) = delete;
    UdpRelay& operator=(const UdpRelay&) = delete;

    [[nodiscard]] std::uint16_t port() const { return port_; }
    void cut() { cut_.store(true); }
    void repair() { cut_.store(false); }

private:
    void run(std::uint16_t server_port);

    std::uint16_t port_ = 0;
    std::intptr_t socket_;  // after port_, which opening the socket fills in
    std::atomic<bool> cut_{false};
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

}  // namespace edgecross::net::testing
