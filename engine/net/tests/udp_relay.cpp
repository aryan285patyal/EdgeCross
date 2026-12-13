#include "udp_relay.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <array>
#include <stdexcept>

namespace edgecross::net::testing {

namespace {

#ifdef _WIN32
using Socket = SOCKET;
using AddressLength = int;
void close_socket(Socket socket) { closesocket(socket); }
void start_sockets() {
    static const int started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data);
    }();
    if (started != 0) throw std::runtime_error("WSAStartup failed");
}
void set_receive_timeout(Socket socket, int milliseconds) {
    const DWORD timeout = static_cast<DWORD>(milliseconds);
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
}
#else
using Socket = int;
using AddressLength = socklen_t;
void close_socket(Socket socket) { ::close(socket); }
void start_sockets() {}
void set_receive_timeout(Socket socket, int milliseconds) {
    const timeval timeout{milliseconds / 1000, milliseconds % 1000 * 1000};
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
}
#endif

sockaddr_in loopback(std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    return address;
}

Socket bound_socket(std::uint16_t& port) {
    start_sockets();
    const Socket socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in address = loopback(0);
    AddressLength length = sizeof address;
    if (bind(socket, reinterpret_cast<sockaddr*>(&address), length) != 0 ||
        getsockname(socket, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        throw std::runtime_error("cannot open a UDP socket");
    }
    port = ntohs(address.sin_port);
    return socket;
}

}  // namespace

std::uint16_t free_udp_port() {
    std::uint16_t port = 0;
    close_socket(bound_socket(port));
    return port;
}

UdpRelay::UdpRelay(std::uint16_t server_port) : socket_(static_cast<std::intptr_t>(bound_socket(port_))) {
    set_receive_timeout(static_cast<Socket>(socket_), 50);
    thread_ = std::thread([this, server_port] { run(server_port); });
}

UdpRelay::~UdpRelay() {
    stop_.store(true);
    thread_.join();
    close_socket(static_cast<Socket>(socket_));
}

void UdpRelay::run(std::uint16_t server_port) {
    const auto socket = static_cast<Socket>(socket_);
    const sockaddr_in server = loopback(server_port);
    sockaddr_in client{};
    std::array<char, 65536> packet;
    while (!stop_.load()) {
        sockaddr_in from{};
        AddressLength length = sizeof from;
        const auto size = recvfrom(socket, packet.data(), static_cast<int>(packet.size()), 0,
                                   reinterpret_cast<sockaddr*>(&from), &length);
        if (size <= 0 || cut_.load()) continue;  // timeout, or the cable is unplugged
        const bool from_server = from.sin_port == server.sin_port;
        if (!from_server) client = from;
        const sockaddr_in& to = from_server ? client : server;
        sendto(socket, packet.data(), static_cast<int>(size), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    }
}

}  // namespace edgecross::net::testing
