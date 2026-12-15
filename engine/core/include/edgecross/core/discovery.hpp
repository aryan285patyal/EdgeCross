#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace edgecross::core {

// Finding EdgeCross devices on the local network with multicast DNS (RFC 6762)
// and DNS service discovery (RFC 6763), as in docs/discovery.md. This part
// only builds and reads the packets; engine/net sends and receives them.
// Discovery only lists devices: connecting still needs pairing.

inline constexpr std::string_view discovery_service = "_edgecross._udp.local";
inline constexpr std::string_view mdns_group = "224.0.0.251";
inline constexpr std::uint16_t mdns_port = 5353;
// How long others may remember an announcement (RFC 6762 recommends 120 s for SRV).
inline constexpr std::uint32_t announcement_ttl_seconds = 120;

// What a device tells others about itself.
struct Announcement {
    std::string id;           // device_id() of its certificate, as in "devices.list"
    std::string name;         // what it calls itself
    std::uint16_t port = 0;   // the UDP port where it accepts pairing and links; 0 if it does not
    std::uint32_t protocol_version = 0;  // its link_protocol_version
    std::string app_version;

    friend bool operator==(const Announcement&, const Announcement&) = default;
};

// A question for every EdgeCross device on the network.
[[nodiscard]] std::string discovery_query();

// The answer that describes `device`. A TTL of 0 says goodbye: the device is
// going away.
[[nodiscard]] std::string announcement_packet(const Announcement& device,
                                              std::uint32_t ttl_seconds = announcement_ttl_seconds);

// Whether the packet is a query that asks for EdgeCross devices.
[[nodiscard]] bool asks_for_devices(std::string_view packet);

struct HeardAnnouncement {
    Announcement device;
    std::uint32_t ttl_seconds = 0;  // 0: goodbye
};

// The EdgeCross devices an answer describes. Ignores everything else in it,
// and returns nothing for packets that are not well-formed answers.
[[nodiscard]] std::vector<HeardAnnouncement> read_announcements(std::string_view packet);

// A device that was heard on the network recently.
struct NearbyDevice {
    Announcement device;
    std::string address;  // the IP address its announcement came from
};

// The devices heard on the network, until their announcement expires or they
// say goodbye. Not thread-safe.
class NearbyDevices {
public:
    using Clock = std::chrono::steady_clock;

    // `own_id` is this device's id: its own announcements are not listed.
    explicit NearbyDevices(std::string own_id) : own_id_(std::move(own_id)) {}

    // Returns whether the list changed.
    bool heard(const HeardAnnouncement& announcement, const std::string& address, Clock::time_point now);
    // Drops what expired. Returns whether the list changed.
    bool expire(Clock::time_point now);
    // Sorted by name, then id.
    [[nodiscard]] std::vector<NearbyDevice> devices() const;

private:
    struct Entry {
        NearbyDevice device;
        Clock::time_point expires;
    };
    std::string own_id_;
    std::map<std::string, Entry> entries_;  // by id
};

// When to ask the network again: soon after starting, then less and less
// often, up to every `longest`. RFC 6762 section 5.2.
class QuerySchedule {
public:
    using Clock = std::chrono::steady_clock;

    explicit QuerySchedule(Clock::time_point start, std::chrono::seconds longest = std::chrono::seconds(30))
        : next_(start), longest_(longest) {}

    // Returns whether to send a query now, and if so plans the next one.
    bool due(Clock::time_point now);
    // Asks again soon, for example when someone looks at the list.
    void hurry(Clock::time_point now);

private:
    Clock::time_point next_;
    std::chrono::seconds interval_{1};
    std::chrono::seconds longest_;
};

}  // namespace edgecross::core
