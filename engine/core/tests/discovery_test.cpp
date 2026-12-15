#include "edgecross/core/discovery.hpp"

#include <gtest/gtest.h>

#include <string>

using namespace edgecross::core;
using namespace std::chrono_literals;

namespace {

const Announcement ubuntu{"0123456789abcdef", "ubuntu-desk", 24850, 2, "0.3.0"};
const Announcement windows{"fedcba9876543210", "WINDOWS-PC", 0, 2, "0.3.0"};

// A real-world answer shape: compressed names, an A record, and a question.
std::string compressed_answer() {
    std::string p;
    const auto u16 = [&](int v) {
        p.push_back(static_cast<char>(v >> 8));
        p.push_back(static_cast<char>(v & 0xff));
    };
    const auto label = [&](const std::string& text) {
        p.push_back(static_cast<char>(text.size()));
        p += text;
    };
    u16(0);
    u16(0x8400);
    u16(1);  // a question, as some responders repeat it
    u16(3);
    u16(0);
    u16(1);  // one additional: an A record
    // Question: _edgecross._udp.local PTR IN, at offset 12
    label("_edgecross");
    label("_udp");
    label("local");
    p.push_back('\0');
    u16(12);
    u16(1);
    // PTR: owner points to the question's name
    u16(0xc00c);
    u16(12);
    u16(1);
    u16(0);
    u16(120);
    const std::size_t instance_at = p.size() + 2;
    u16(1 + 23 + 2);
    label("Desk (0123456789abcdef)");
    u16(0xc00c);
    // SRV: owner points to the instance name
    u16(0xc000 | static_cast<int>(instance_at));
    u16(33);
    u16(0x8001);
    u16(0);
    u16(120);
    u16(6 + 1 + 16 + 2);
    u16(0);
    u16(0);
    u16(24850);
    label("0123456789abcdef");
    u16(0xc000 | (12 + 16));  // "local" from the question
    // TXT, with upper-case keys and an entry without a value
    u16(0xc000 | static_cast<int>(instance_at));
    u16(16);
    u16(0x8001);
    u16(0);
    u16(120);
    const std::string entries[] = {"ID=0123456789abcdef", "name=Desk", "v=2", "flag"};
    int length = 0;
    for (const auto& entry : entries) length += 1 + static_cast<int>(entry.size());
    u16(length);
    for (const auto& entry : entries) label(entry);
    // A record
    u16(0xc000 | 28);
    u16(1);
    u16(0x8001);
    u16(0);
    u16(120);
    u16(4);
    p += std::string("\xc0\xa8\x01\x05", 4);
    return p;
}

}  // namespace

TEST(Discovery, AnAnnouncementReadsBackAsTheSameDevice) {
    const auto heard = read_announcements(announcement_packet(ubuntu));
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard[0].device, ubuntu);
    EXPECT_EQ(heard[0].ttl_seconds, announcement_ttl_seconds);
}

TEST(Discovery, AGoodbyeHasNoTimeToLive) {
    const auto heard = read_announcements(announcement_packet(windows, 0));
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard[0].device, windows);
    EXPECT_EQ(heard[0].ttl_seconds, 0u);
}

TEST(Discovery, NamesThatDoNotFitALabelAreCutWithoutBreakingCharacters) {
    Announcement long_name = ubuntu;
    long_name.name = std::string(70, 'x') + "\xc3\xa9";  // ends in é
    const auto heard = read_announcements(announcement_packet(long_name));
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard[0].device.name, long_name.name);  // the TXT record keeps it whole
}

TEST(Discovery, CompressedAnswersFromOtherImplementationsAreRead) {
    const auto heard = read_announcements(compressed_answer());
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard[0].device.id, "0123456789abcdef");
    EXPECT_EQ(heard[0].device.name, "Desk");
    EXPECT_EQ(heard[0].device.port, 24850);
    EXPECT_EQ(heard[0].device.protocol_version, 2u);
}

TEST(Discovery, OurQueryAsksForDevicesAndAnAnswerDoesNot) {
    EXPECT_TRUE(asks_for_devices(discovery_query()));
    EXPECT_FALSE(asks_for_devices(announcement_packet(ubuntu)));
    EXPECT_TRUE(read_announcements(discovery_query()).empty());
}

TEST(Discovery, BrokenPacketsAreIgnored) {
    const std::string good = announcement_packet(ubuntu);
    for (std::size_t length = 0; length < good.size(); ++length) {
        EXPECT_TRUE(read_announcements(good.substr(0, length)).empty()) << length;
        (void)asks_for_devices(good.substr(0, length));
    }
    // A compression pointer that points at itself.
    std::string loop("\0\0\x84\0\0\x01\0\0\0\0\0\0\xc0\x0c", 14);
    EXPECT_TRUE(read_announcements(loop).empty());
}

TEST(Discovery, AnswersWithoutAValidIdAreIgnored) {
    Announcement odd = ubuntu;
    odd.id = "not-an-id";
    EXPECT_TRUE(read_announcements(announcement_packet(odd)).empty());
}

TEST(NearbyDevices, ListsDevicesUntilTheyExpireOrSayGoodbye) {
    NearbyDevices nearby(windows.id);
    const auto start = NearbyDevices::Clock::time_point{} + 1h;

    EXPECT_TRUE(nearby.heard({ubuntu, 120}, "192.168.1.5", start));
    EXPECT_FALSE(nearby.heard({ubuntu, 120}, "192.168.1.5", start + 1s));  // nothing new
    ASSERT_EQ(nearby.devices().size(), 1u);
    EXPECT_EQ(nearby.devices()[0].address, "192.168.1.5");

    EXPECT_TRUE(nearby.heard({ubuntu, 120}, "192.168.1.9", start + 2s));  // moved
    EXPECT_EQ(nearby.devices()[0].address, "192.168.1.9");

    EXPECT_FALSE(nearby.expire(start + 121s));
    EXPECT_TRUE(nearby.expire(start + 122s));
    EXPECT_TRUE(nearby.devices().empty());

    nearby.heard({ubuntu, 120}, "192.168.1.5", start);
    EXPECT_TRUE(nearby.heard({ubuntu, 0}, "192.168.1.5", start));
    EXPECT_TRUE(nearby.devices().empty());
}

TEST(NearbyDevices, ThisDeviceIsNotListed) {
    NearbyDevices nearby(windows.id);
    EXPECT_FALSE(nearby.heard({windows, 120}, "192.168.1.2", {}));
    EXPECT_TRUE(nearby.devices().empty());
}

TEST(NearbyDevices, AreSortedByName) {
    NearbyDevices nearby("");
    nearby.heard({ubuntu, 120}, "a", {});
    nearby.heard({windows, 120}, "b", {});
    const auto list = nearby.devices();
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].device.name, "WINDOWS-PC");
    EXPECT_EQ(list[1].device.name, "ubuntu-desk");
}

TEST(QuerySchedule, AsksLessAndLessOftenUntilHurried) {
    const auto start = QuerySchedule::Clock::time_point{} + 1h;
    QuerySchedule schedule(start, 8s);
    EXPECT_TRUE(schedule.due(start));
    EXPECT_FALSE(schedule.due(start + 999ms));
    EXPECT_TRUE(schedule.due(start + 1s));   // then 2 s
    EXPECT_FALSE(schedule.due(start + 2s));
    EXPECT_TRUE(schedule.due(start + 3s));   // then 4 s
    EXPECT_TRUE(schedule.due(start + 7s));   // then 8 s
    EXPECT_TRUE(schedule.due(start + 15s));  // the longest
    EXPECT_FALSE(schedule.due(start + 22s));
    EXPECT_TRUE(schedule.due(start + 23s));

    schedule.hurry(start + 24s);
    EXPECT_TRUE(schedule.due(start + 24s));
    EXPECT_TRUE(schedule.due(start + 25s));
}
