#include "edgecross/net/multicast_socket.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace edgecross::net {

namespace {

#ifdef _WIN32
using Native = SOCKET;
using Length = int;
constexpr Native no_socket = INVALID_SOCKET;
int last_error() { return WSAGetLastError(); }
void close_native(Native socket) { closesocket(socket); }

// Winsock counts its users, so every socket may start and end it.
struct Winsock {
    Winsock() {
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw std::runtime_error("cannot start Windows networking");
    }
    ~Winsock() { WSACleanup(); }
};
#else
using Native = int;
using Length = std::size_t;
constexpr Native no_socket = -1;
int last_error() { return errno; }
void close_native(Native socket) { ::close(socket); }
#endif

Native native(std::uintptr_t socket) { return static_cast<Native>(socket); }

std::string error_text(const char* what) { return std::string(what) + " (error " + std::to_string(last_error()) + ")"; }

template <typename T>
bool set_option(Native socket, int level, int name, const T& value) {
    return setsockopt(socket, level, name, reinterpret_cast<const char*>(&value), sizeof(value)) == 0;
}

// The IPv4 addresses of the interfaces that are up and can multicast, without
// loopback unless there is nothing else (then tests on one machine still work).
std::vector<std::uint32_t> multicast_interfaces() {
    std::vector<std::uint32_t> found;
    std::vector<std::uint32_t> loopback;
#ifdef _WIN32
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buffer;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                      nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    if (result == NO_ERROR) {
        for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter != nullptr;
             adapter = adapter->Next) {
            if (adapter->OperStatus != IfOperStatusUp || (adapter->Flags & IP_ADAPTER_NO_MULTICAST) != 0) continue;
            for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
                const auto* address = reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr);
                if (address->sin_family != AF_INET) continue;
                auto& list = adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK ? loopback : found;
                list.push_back(address->sin_addr.s_addr);
            }
        }
    }
#else
    ifaddrs* all = nullptr;
    if (getifaddrs(&all) == 0) {
        for (const ifaddrs* entry = all; entry != nullptr; entry = entry->ifa_next) {
            if (entry->ifa_addr == nullptr || entry->ifa_addr->sa_family != AF_INET) continue;
            if ((entry->ifa_flags & IFF_UP) == 0 || (entry->ifa_flags & IFF_MULTICAST) == 0) continue;
            std::uint32_t address = 0;
            std::memcpy(&address, &reinterpret_cast<const sockaddr_in*>(entry->ifa_addr)->sin_addr, sizeof(address));
            auto& list = (entry->ifa_flags & IFF_LOOPBACK) != 0 ? loopback : found;
            list.push_back(address);
        }
        freeifaddrs(all);
    }
#endif
    std::vector<std::uint32_t>& chosen = found.empty() ? loopback : found;
    std::sort(chosen.begin(), chosen.end());
    chosen.erase(std::unique(chosen.begin(), chosen.end()), chosen.end());
    return chosen;
}

}  // namespace

MulticastSocket::MulticastSocket(const std::string& group, std::uint16_t port) : socket_(0), group_(0), port_(port) {
#ifdef _WIN32
    static Winsock winsock;  // for the life of the program
#endif
    in_addr group_address{};
    if (inet_pton(AF_INET, group.c_str(), &group_address) != 1) throw std::invalid_argument("not an IPv4 group");
    std::memcpy(&group_, &group_address, sizeof(group_));

    const Native socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket == no_socket) throw std::runtime_error(error_text("cannot open a UDP socket"));
    socket_ = static_cast<std::uintptr_t>(socket);

    const int yes = 1;
    set_option(socket, SOL_SOCKET, SO_REUSEADDR, yes);  // other mDNS programs use the same port
#ifdef SO_REUSEPORT
    set_option(socket, SOL_SOCKET, SO_REUSEPORT, yes);
#endif
    sockaddr_in bound{};
    bound.sin_family = AF_INET;
    bound.sin_port = htons(port);
    bound.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(socket, reinterpret_cast<const sockaddr*>(&bound), sizeof(bound)) != 0) {
        const std::string message = error_text(("cannot use UDP port " + std::to_string(port)).c_str());
        close_native(socket);
        throw std::runtime_error(message);
    }
    const int ttl = 255;  // RFC 6762 section 11; an int, which Windows needs and Linux takes too
    set_option(socket, IPPROTO_IP, IP_MULTICAST_TTL, ttl);
    const int loop = 1;  // other programs on this machine hear it too
    set_option(socket, IPPROTO_IP, IP_MULTICAST_LOOP, loop);
    refresh_interfaces();
}

MulticastSocket::~MulticastSocket() { close_native(native(socket_)); }

void MulticastSocket::refresh_interfaces() {
    for (const std::uint32_t address : multicast_interfaces()) {
        if (std::find(interfaces_.begin(), interfaces_.end(), address) != interfaces_.end()) continue;
        ip_mreq membership{};
        std::memcpy(&membership.imr_multiaddr, &group_, sizeof(group_));
        std::memcpy(&membership.imr_interface, &address, sizeof(address));
        // Fails if this socket already joined there, e.g. for a second address
        // of the same interface; sending there still works.
        set_option(native(socket_), IPPROTO_IP, IP_ADD_MEMBERSHIP, membership);
        interfaces_.push_back(address);
    }
}

void MulticastSocket::send(std::string_view bytes) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(port_);
    std::memcpy(&to.sin_addr, &group_, sizeof(group_));
    for (const std::uint32_t address : interfaces_) {
        in_addr from{};
        std::memcpy(&from, &address, sizeof(address));
        if (!set_option(native(socket_), IPPROTO_IP, IP_MULTICAST_IF, from)) continue;
        sendto(native(socket_), bytes.data(), static_cast<Length>(bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
               sizeof(to));
    }
}

std::optional<MulticastSocket::Packet> MulticastSocket::receive(std::chrono::milliseconds timeout) {
#ifdef _WIN32
    WSAPOLLFD wait{native(socket_), POLLRDNORM, 0};
    if (WSAPoll(&wait, 1, static_cast<INT>(timeout.count())) <= 0) return std::nullopt;
#else
    pollfd wait{native(socket_), POLLIN, 0};
    if (poll(&wait, 1, static_cast<int>(timeout.count())) <= 0) return std::nullopt;
#endif
    std::array<char, 9000> buffer{};  // RFC 6762 section 17
    sockaddr_in from{};
#ifdef _WIN32
    int from_size = sizeof(from);
#else
    socklen_t from_size = sizeof(from);
#endif
    const auto received = recvfrom(native(socket_), buffer.data(), static_cast<Length>(buffer.size()), 0,
                                   reinterpret_cast<sockaddr*>(&from), &from_size);
    if (received < 0) return std::nullopt;
    std::array<char, INET_ADDRSTRLEN> text{};
    inet_ntop(AF_INET, &from.sin_addr, text.data(), text.size());
    return Packet{std::string(buffer.data(), static_cast<std::size_t>(received)), text.data()};
}

}  // namespace edgecross::net
