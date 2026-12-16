#include "edgecross/net/quic_link.hpp"

#include <gtest/gtest.h>
#include <msquic.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

#include "edgecross/core/bounded_queue.hpp"
#include "edgecross/core/pem.hpp"
#include "test_link.hpp"
#include "udp_relay.hpp"

using namespace edgecross;
using namespace edgecross::core;
using namespace std::chrono_literals;
using edgecross::net::QuicLink;
using edgecross::net::testing::free_udp_port;
using edgecross::net::testing::test_config;
using edgecross::net::testing::UdpRelay;

namespace {

// A QuicLink whose events the test takes one by one.
class Device {
public:
    explicit Device(const LinkConfig& config, QuicLink::Purpose purpose = QuicLink::Purpose::link)
        : link(config, [this](LinkEvent event) { events_.push(std::move(event)); }, purpose) {}

    // The next event, which must be a T.
    template <class T>
    std::optional<T> next(std::chrono::milliseconds timeout = 5s) {
        const auto event = events_.wait_pop(timeout);
        if (!event) {
            ADD_FAILURE() << "no event";
            return std::nullopt;
        }
        last_connection = event->connection;
        if (const T* what = std::get_if<T>(&event->what)) return *what;
        ADD_FAILURE() << "a different event, number " << event->what.index();
        if (const auto* closed = std::get_if<LinkClosed>(&event->what)) ADD_FAILURE() << closed->error;
        return std::nullopt;
    }
    // The LinkClosed of a connection, after a LinkOpened that may come first:
    // a client finishes its half of the handshake before the server has
    // checked the client's certificate.
    std::optional<LinkClosed> closed_maybe_after_opened(std::chrono::milliseconds timeout = 5s) {
        const auto event = events_.wait_pop(timeout);
        if (!event) {
            ADD_FAILURE() << "no event";
            return std::nullopt;
        }
        last_connection = event->connection;
        if (const auto* closed = std::get_if<LinkClosed>(&event->what)) return *closed;
        if (std::holds_alternative<LinkOpened>(event->what)) return next<LinkClosed>(timeout);
        ADD_FAILURE() << "a different event, number " << event->what.index();
        return std::nullopt;
    }
    bool quiet_for(std::chrono::milliseconds time) { return !events_.wait_pop(time).has_value(); }
    // The next event, whatever it is.
    std::optional<LinkEvent> next_event(std::chrono::milliseconds timeout = 5s) {
        auto event = events_.wait_pop(timeout);
        if (!event) ADD_FAILURE() << "no event";
        return event;
    }

    std::uint64_t last_connection = 0;

private:
    BoundedQueue<LinkEvent> events_{1000};

public:
    QuicLink link;  // last: its callbacks use events_
};

std::vector<std::uint8_t> certificate_of(const std::string& device) {
    std::ifstream file(std::filesystem::path(TEST_CERTIFICATES) / (device + ".crt"));
    return certificate_from_pem(std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()});
}

// Accepts the certificates of `peers` instead of a link file's one.
LinkConfig paired_config(LinkConfig config, const std::vector<std::string>& peers) {
    config.peer_certificate.clear();
    for (const std::string& peer : peers) config.peer_certificates.push_back(certificate_of(peer));
    return config;
}

class QuicLinkTest : public ::testing::Test {
protected:
    const std::uint16_t port = free_udp_port();
    const LinkConfig listening = test_config("ubuntu", "windows", ListenOn{port});
    const LinkConfig connecting = test_config("windows", "ubuntu", ConnectTo{"127.0.0.1", port});

    static void open(Device& client, Device& server) {
        client.link.connect();
        ASSERT_TRUE(client.next<LinkOpened>());
        ASSERT_TRUE(client.link.send_stream("hello"));
        ASSERT_TRUE(server.next<LinkOpened>());
        ASSERT_EQ(server.next<LinkStreamBytes>().value().bytes, "hello");
    }
};

}  // namespace

TEST_F(QuicLinkTest, CarriesStreamBytesAndDatagramsBothWays) {
    Device server(listening);
    Device client(connecting);
    open(client, server);
    EXPECT_TRUE(server.link.send_stream("welcome"));
    EXPECT_EQ(client.next<LinkStreamBytes>().value().bytes, "welcome");
    EXPECT_TRUE(client.link.send_datagram("motion"));
    EXPECT_EQ(server.next<LinkDatagram>().value().bytes, "motion");
    EXPECT_TRUE(server.link.send_datagram("other way"));
    EXPECT_EQ(client.next<LinkDatagram>().value().bytes, "other way");
}

TEST_F(QuicLinkTest, CarriesBulkDataBothWaysWithoutHoldingUpMessages) {
    Device client(connecting), server(listening);
    open(client, server);
    const std::string clipboard(10 * 1024 * 1024, 'c');
    ASSERT_TRUE(client.link.send_bulk(clipboard));
    ASSERT_TRUE(client.link.send_stream("key"));
    // The first parts of the clipboard may leave before the key, but the key
    // overtakes the rest, which arrives complete afterwards.
    std::string received;
    std::optional<std::size_t> received_before_key;
    while (!received_before_key || received.size() < clipboard.size()) {
        const auto event = server.next_event(10s);
        if (!event) break;
        if (const auto* part = std::get_if<LinkBulkBytes>(&event->what)) {
            received += part->bytes;
        } else if (const auto* message = std::get_if<LinkStreamBytes>(&event->what)) {
            EXPECT_EQ(message->bytes, "key");
            received_before_key = received.size();
        }
    }
    ASSERT_TRUE(received_before_key);
    EXPECT_LT(*received_before_key, clipboard.size());
    EXPECT_EQ(received, clipboard);
    ASSERT_TRUE(server.link.send_bulk("back"));
    EXPECT_EQ(client.next<LinkBulkBytes>().value().bytes, "back");
}

TEST_F(QuicLinkTest, RefusesToConnectToADeviceWithAnotherCertificate) {
    Device server(test_config("stranger", "windows", ListenOn{port}));
    Device client(connecting);
    client.link.connect();
    const auto closed = client.next<LinkClosed>();  // and never LinkOpened
    ASSERT_TRUE(closed);
    EXPECT_NE(closed->error.find("the device that answers is not paired with this one"), std::string::npos)
        << closed->error;
    EXPECT_FALSE(closed->refused);
    EXPECT_FALSE(client.link.active());
    EXPECT_FALSE(client.link.send_stream("secret"));

    const auto refused = server.next<LinkClosed>();  // the other side says why, too
    ASSERT_TRUE(refused);
    EXPECT_NE(refused->error.find("the other device is not paired with this one"), std::string::npos)
        << refused->error;
    EXPECT_TRUE(refused->refused);
}

TEST_F(QuicLinkTest, RefusesAConnectionFromADeviceWithAnotherCertificate) {
    Device server(listening);
    Device client(test_config("stranger", "ubuntu", ConnectTo{"127.0.0.1", port}));
    client.link.connect();
    const auto refused = server.next<LinkClosed>();  // and never LinkOpened
    ASSERT_TRUE(refused);
    EXPECT_NE(refused->error.find("a device that is not paired with this one tried to connect"), std::string::npos)
        << refused->error;
    EXPECT_TRUE(server.quiet_for(200ms));

    // The stranger may believe it is connected until it hears back.
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (client.link.active() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(10ms);
    EXPECT_FALSE(client.link.active());
}

// msquic lets a client without any certificate through unless the application
// objects, so this uses msquic directly to be such a client.
TEST_F(QuicLinkTest, RefusesAConnectionWithoutACertificate) {
    Device server(listening);

    const QUIC_API_TABLE* quic = nullptr;
    ASSERT_TRUE(QUIC_SUCCEEDED(MsQuicOpen2(&quic)));
    HQUIC registration = nullptr;
    ASSERT_TRUE(QUIC_SUCCEEDED(quic->RegistrationOpen(nullptr, &registration)));
    char name[] = "edgecross";
    const QUIC_BUFFER alpn{sizeof name - 1, reinterpret_cast<std::uint8_t*>(name)};
    HQUIC configuration = nullptr;
    ASSERT_TRUE(QUIC_SUCCEEDED(
        quic->ConfigurationOpen(registration, &alpn, 1, nullptr, 0, nullptr, &configuration)));
    QUIC_CREDENTIAL_CONFIG credentials{};
    credentials.Type = QUIC_CREDENTIAL_TYPE_NONE;
    credentials.Flags = QUIC_CREDENTIAL_FLAG_CLIENT | QUIC_CREDENTIAL_FLAG_NO_CERTIFICATE_VALIDATION;
    ASSERT_TRUE(QUIC_SUCCEEDED(quic->ConfigurationLoadCredential(configuration, &credentials)));
    HQUIC connection = nullptr;
    const QUIC_CONNECTION_CALLBACK_HANDLER ignore = [](HQUIC, void*, QUIC_CONNECTION_EVENT*) -> QUIC_STATUS {
        return QUIC_STATUS_SUCCESS;
    };
    ASSERT_TRUE(QUIC_SUCCEEDED(quic->ConnectionOpen(registration, ignore, nullptr, &connection)));
    ASSERT_TRUE(QUIC_SUCCEEDED(
        quic->ConnectionStart(connection, configuration, QUIC_ADDRESS_FAMILY_UNSPEC, "127.0.0.1", port)));

    EXPECT_TRUE(server.next<LinkClosed>());  // and never LinkOpened
    EXPECT_FALSE(server.link.active());
    EXPECT_TRUE(server.quiet_for(200ms));

    quic->ConnectionClose(connection);
    quic->ConfigurationClose(configuration);
    quic->RegistrationClose(registration);
    MsQuicClose(quic);
}

TEST_F(QuicLinkTest, SaysWhereNobodyAnswers) {
    Device client(connecting);
    client.link.connect();
    EXPECT_TRUE(client.link.active());
    const auto closed = client.next<LinkClosed>(10s);
    ASSERT_TRUE(closed);
    EXPECT_NE(closed->error.find("127.0.0.1, UDP port " + std::to_string(port)), std::string::npos) << closed->error;
}

TEST_F(QuicLinkTest, ClosingTellsTheOtherDeviceWhy) {
    Device server(listening);
    Device client(connecting);
    open(client, server);
    server.link.close(CloseReason::injection_unavailable);
    const auto closed = client.next<LinkClosed>();
    ASSERT_TRUE(closed);
    EXPECT_EQ(closed->peer_code, static_cast<std::uint64_t>(CloseReason::injection_unavailable));
    EXPECT_TRUE(server.next<LinkClosed>());  // also reported on the side that closed
}

TEST_F(QuicLinkTest, ConnectsAgainWithANewNumber) {
    Device server(listening);
    Device client(connecting);
    open(client, server);
    const auto first = client.last_connection;
    client.link.close(CloseReason::normal);
    ASSERT_TRUE(client.next<LinkClosed>());
    ASSERT_TRUE(server.next<LinkClosed>());
    open(client, server);
    EXPECT_GT(client.last_connection, first);
}

TEST_F(QuicLinkTest, ASecondConnectionIsTurnedAwayAndTheFirstStays) {
    Device server(listening);
    Device client(connecting);
    open(client, server);
    Device second(connecting);
    second.link.connect();
    ASSERT_TRUE(second.next<LinkOpened>());
    const auto closed = second.next<LinkClosed>();
    ASSERT_TRUE(closed);
    EXPECT_EQ(closed->peer_code, static_cast<std::uint64_t>(CloseReason::busy));
    EXPECT_TRUE(client.link.send_stream("still here"));
    EXPECT_EQ(server.next<LinkStreamBytes>().value().bytes, "still here");
}

TEST_F(QuicLinkTest, BothDevicesNoticeAPulledCableWithinTwoSeconds) {
    Device server(listening);
    UdpRelay relay(port);
    Device client(test_config("windows", "ubuntu", ConnectTo{"127.0.0.1", relay.port()}));
    open(client, server);
    EXPECT_TRUE(client.quiet_for(1500ms));  // an idle connection stays open

    relay.cut();
    const auto start = std::chrono::steady_clock::now();
    const auto lost = client.next<LinkClosed>();
    ASSERT_TRUE(lost);
    EXPECT_EQ(lost->error, "the other device stopped answering");
    EXPECT_TRUE(server.next<LinkClosed>());
    EXPECT_LT(std::chrono::steady_clock::now() - start, 2s);
}

TEST_F(QuicLinkTest, ExplainsAMissingFileAndRefusesAMismatchedKey) {
    LinkConfig config = listening;
    config.private_key = "missing.key";
    EXPECT_THROW(
        {
            try {
                Device device(config);
            } catch (const std::runtime_error& error) {
                EXPECT_NE(std::string(error.what()).find("missing.key"), std::string::npos) << error.what();
                throw;
            }
        },
        std::runtime_error);

    config = listening;
    config.private_key = test_config("stranger", "windows", ListenOn{port}).private_key;
    EXPECT_THROW(Device device(config), std::runtime_error);  // not this certificate's key
}

TEST_F(QuicLinkTest, AcceptsEveryPairedDeviceAndSaysWhichOneConnected) {
    Device server(paired_config(listening, {"windows", "stranger"}));
    Device client(paired_config(test_config("stranger", "ubuntu", ConnectTo{"127.0.0.1", port}), {"ubuntu"}));
    client.link.connect();
    const auto opened = client.next<LinkOpened>();
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened->peer_certificate, certificate_of("ubuntu"));
    EXPECT_EQ(opened->peer_address, "127.0.0.1");
    ASSERT_TRUE(client.link.send_stream("hi"));
    const auto accepted = server.next<LinkOpened>();
    ASSERT_TRUE(accepted);
    EXPECT_EQ(accepted->peer_certificate, certificate_of("stranger"));
    EXPECT_EQ(accepted->peer_address, "127.0.0.1");
}

TEST_F(QuicLinkTest, NobodyGetsInWithoutPairedDevices) {
    Device server(paired_config(listening, {}));
    Device client(connecting);
    client.link.connect();
    const auto closed = client.closed_maybe_after_opened();
    ASSERT_TRUE(closed);
    EXPECT_TRUE(closed->refused);
}

TEST_F(QuicLinkTest, PairingAcceptsAStrangerAndSaysWhoItIs) {
    Device server(paired_config(listening, {}), QuicLink::Purpose::pairing);
    Device client(paired_config(test_config("stranger", "ubuntu", ConnectTo{"127.0.0.1", port}), {}),
                  QuicLink::Purpose::pairing);
    client.link.connect();
    const auto opened = client.next<LinkOpened>();
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened->peer_certificate, certificate_of("ubuntu"));
    ASSERT_TRUE(client.link.send_stream("pair?"));
    const auto accepted = server.next<LinkOpened>();
    ASSERT_TRUE(accepted);
    EXPECT_EQ(accepted->peer_certificate, certificate_of("stranger"));
    EXPECT_EQ(server.next<LinkStreamBytes>().value().bytes, "pair?");
}

TEST_F(QuicLinkTest, PairingAndTheLinkShareThePort) {
    Device link_server(listening);
    Device pairing_server(paired_config(listening, {}), QuicLink::Purpose::pairing);

    Device pairing_client(paired_config(test_config("stranger", "ubuntu", ConnectTo{"127.0.0.1", port}), {}),
                          QuicLink::Purpose::pairing);
    pairing_client.link.connect();
    ASSERT_TRUE(pairing_client.next<LinkOpened>());
    ASSERT_TRUE(pairing_client.link.send_stream("pair"));
    ASSERT_TRUE(pairing_server.next<LinkOpened>());

    Device link_client(connecting);
    open(link_client, link_server);
    EXPECT_EQ(pairing_server.next<LinkStreamBytes>().value().bytes, "pair");
}

TEST_F(QuicLinkTest, TheLinkCannotUseThePairingProtocol) {
    Device pairing_server(paired_config(listening, {}), QuicLink::Purpose::pairing);
    Device client(connecting);
    client.link.connect();
    EXPECT_TRUE(client.next<LinkClosed>());
}
