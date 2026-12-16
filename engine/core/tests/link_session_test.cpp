#include "edgecross/core/link_session.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace edgecross;
using namespace edgecross::core;

namespace {

class FakeTransport : public LinkTransport {
public:
    bool send_stream(std::string bytes) override {
        stream += bytes;
        return true;
    }
    bool send_datagram(std::string bytes) override {
        datagrams.push_back(std::move(bytes));
        return true;
    }
    bool send_bulk(std::string bytes) override {
        bulk += bytes;
        return true;
    }
    std::string stream;
    std::string bulk;
    std::vector<std::string> datagrams;
};

class FakeHandler : public LinkSessionHandler {
public:
    void on_ready(const DeviceInfo& peer) override { ready.push_back(peer); }
    void on_message(const v1::StreamMessage& message) override { messages.push_back(message); }
    void on_message(const v1::DatagramMessage& message) override { datagrams.push_back(message); }
    void on_message(const v1::BulkMessage& message) override {
        bulk.push_back(message);
        ready_when_bulk_arrived.push_back(!ready.empty());
    }
    std::vector<DeviceInfo> ready;
    std::vector<v1::BulkMessage> bulk;
    std::vector<bool> ready_when_bulk_arrived;
    std::vector<v1::StreamMessage> messages;
    std::vector<v1::DatagramMessage> datagrams;
};

std::string hello_frame(std::uint32_t version = link_protocol_version, const std::string& name = "Ubuntu") {
    v1::StreamMessage message;
    message.mutable_hello()->set_protocol_version(version);
    message.mutable_hello()->set_app_version("0.2.0");
    message.mutable_hello()->set_device_name(name);
    return encode_frame(message.SerializeAsString());
}

std::string key_frame() {
    v1::StreamMessage message;
    message.mutable_key()->set_hid_usage(4);
    message.mutable_key()->set_pressed(true);
    return encode_frame(message.SerializeAsString());
}

std::string motion_datagram() {
    v1::DatagramMessage message;
    message.mutable_motion()->set_total_dx(7);
    return message.SerializeAsString();
}

class LinkSessionTest : public ::testing::Test {
protected:
    FakeTransport transport;
    FakeHandler handler;
    LinkSession session{DeviceInfo{"Windows", "0.1.0"}, transport, handler};
};

}  // namespace

TEST_F(LinkSessionTest, StartSaysHello) {
    session.start();
    FrameDecoder decoder(1000);
    const auto frames = decoder.push(transport.stream);
    ASSERT_EQ(frames.size(), 1u);
    v1::StreamMessage message;
    ASSERT_TRUE(message.ParseFromString(frames[0]));
    EXPECT_EQ(message.hello().protocol_version(), link_protocol_version);
    EXPECT_EQ(message.hello().app_version(), "0.1.0");
    EXPECT_EQ(message.hello().device_name(), "Windows");
    EXPECT_FALSE(session.ready());
}

TEST_F(LinkSessionTest, IsReadyAfterACompatibleHello) {
    EXPECT_EQ(session.on_stream_bytes(hello_frame()), std::nullopt);
    EXPECT_TRUE(session.ready());
    ASSERT_EQ(handler.ready.size(), 1u);
    EXPECT_EQ(handler.ready[0].name, "Ubuntu");
    EXPECT_EQ(handler.ready[0].app_version, "0.2.0");
}

TEST_F(LinkSessionTest, AnOlderPeerIsToldApartFromANewerOne) {
    const auto older = session.on_stream_bytes(hello_frame(link_protocol_version - 1));
    ASSERT_TRUE(older);
    EXPECT_EQ(older->reason, CloseReason::peer_too_old);
    EXPECT_NE(older->message.find("Update EdgeCross on Ubuntu"), std::string::npos) << older->message;

    LinkSession other(DeviceInfo{"Windows", "0.1.0"}, transport, handler);
    const auto newer = other.on_stream_bytes(hello_frame(link_protocol_version + 1));
    ASSERT_TRUE(newer);
    EXPECT_EQ(newer->reason, CloseReason::peer_too_new);
    EXPECT_NE(newer->message.find("Update EdgeCross on this device"), std::string::npos) << newer->message;
    EXPECT_TRUE(handler.ready.empty());
}

TEST_F(LinkSessionTest, NothingIsHandledAfterARefusal) {
    (void)session.on_stream_bytes(hello_frame(99));
    EXPECT_TRUE(session.on_stream_bytes(hello_frame() + key_frame()));
    session.on_datagram(motion_datagram());
    EXPECT_TRUE(handler.ready.empty());
    EXPECT_TRUE(handler.messages.empty());
    EXPECT_TRUE(handler.datagrams.empty());
}

TEST_F(LinkSessionTest, RefusesInputBeforeHello) {
    const auto error = session.on_stream_bytes(key_frame());
    ASSERT_TRUE(error);
    EXPECT_EQ(error->reason, CloseReason::protocol_error);
    EXPECT_TRUE(handler.messages.empty());
}

TEST_F(LinkSessionTest, DeliversMessagesThatArriveWithTheHello) {
    EXPECT_EQ(session.on_stream_bytes(hello_frame() + key_frame()), std::nullopt);
    ASSERT_EQ(handler.messages.size(), 1u);
    EXPECT_EQ(handler.messages[0].key().hid_usage(), 4u);
}

TEST_F(LinkSessionTest, RefusesASecondHello) {
    (void)session.on_stream_bytes(hello_frame());
    EXPECT_TRUE(session.on_stream_bytes(hello_frame()));
}

TEST_F(LinkSessionTest, RefusesUnreadableAndOversizedMessages) {
    const auto unreadable = session.on_stream_bytes(encode_frame("\xFF\xFF\xFF"));
    ASSERT_TRUE(unreadable);
    EXPECT_EQ(unreadable->reason, CloseReason::protocol_error);

    LinkSession other(DeviceInfo{"Windows", "0.1.0"}, transport, handler);
    const std::string too_long = encode_frame(std::string(LinkSession::max_message_size + 1, 'x'));
    const auto oversized = other.on_stream_bytes(std::string_view(too_long).substr(0, 4));
    ASSERT_TRUE(oversized);
    EXPECT_EQ(oversized->reason, CloseReason::protocol_error);
}

TEST_F(LinkSessionTest, MessagesFromANewerAppWithTheSameProtocolAreSkipped) {
    (void)session.on_stream_bytes(hello_frame());
    // Field 100, which this version does not know: an empty oneof here.
    EXPECT_EQ(session.on_stream_bytes(encode_frame(std::string("\xA2\x06\x00", 3))), std::nullopt);
    EXPECT_TRUE(handler.messages.empty());
}

TEST_F(LinkSessionTest, DatagramsCountOnlyAfterTheHandshakeAndBadOnesAreIgnored) {
    session.on_datagram(motion_datagram());
    EXPECT_TRUE(handler.datagrams.empty());
    (void)session.on_stream_bytes(hello_frame());
    session.on_datagram("\xFF\xFF\xFF");
    session.on_datagram(motion_datagram());
    ASSERT_EQ(handler.datagrams.size(), 1u);
    EXPECT_EQ(handler.datagrams[0].motion().total_dx(), 7);
}

TEST_F(LinkSessionTest, ADeviceWithoutANameStillGetsAReadableMessage) {
    const auto error = session.on_stream_bytes(hello_frame(0, ""));
    ASSERT_TRUE(error);
    EXPECT_NE(error->message.find("Update EdgeCross on the other device"), std::string::npos) << error->message;
}

TEST(DescribePeerClose, KnowsEveryReasonAndSurvivesUnknownOnes) {
    // The refusal may overtake the other device's Hello, so it alone must say
    // which device to update.
    EXPECT_NE(describe_peer_close(static_cast<std::uint64_t>(CloseReason::peer_too_old))
                  .find("Update EdgeCross on this device"), std::string::npos);
    EXPECT_NE(describe_peer_close(static_cast<std::uint64_t>(CloseReason::peer_too_new))
                  .find("Update EdgeCross on the other device"), std::string::npos);
    EXPECT_NE(describe_peer_close(static_cast<std::uint64_t>(CloseReason::injection_unavailable)).find("input"),
              std::string::npos);
    EXPECT_NE(describe_peer_close(12345).find("12345"), std::string::npos);
}

TEST_F(LinkSessionTest, APingIsAnsweredWithAPongThatCarriesItsNumber) {
    ASSERT_EQ(session.on_stream_bytes(hello_frame()), std::nullopt);
    v1::DatagramMessage ping;
    ping.mutable_ping()->set_sent_us(1234);

    EXPECT_EQ(session.on_datagram(ping.SerializeAsString()), std::nullopt);

    ASSERT_EQ(transport.datagrams.size(), 1u);
    v1::DatagramMessage answer;
    ASSERT_TRUE(answer.ParseFromString(transport.datagrams[0]));
    ASSERT_TRUE(answer.has_pong());
    EXPECT_EQ(answer.pong().sent_us(), 1234u);
    EXPECT_TRUE(handler.datagrams.empty());
}

TEST_F(LinkSessionTest, APongIsReturnedInsteadOfPassedOn) {
    ASSERT_EQ(session.on_stream_bytes(hello_frame()), std::nullopt);
    v1::DatagramMessage pong;
    pong.mutable_pong()->set_sent_us(99);

    EXPECT_EQ(session.on_datagram(pong.SerializeAsString()), 99u);
    EXPECT_TRUE(handler.datagrams.empty());
    EXPECT_TRUE(transport.datagrams.empty());
}

TEST_F(LinkSessionTest, APingBeforeHelloIsNotAnswered) {
    v1::DatagramMessage ping;
    ping.mutable_ping()->set_sent_us(1);
    EXPECT_EQ(session.on_datagram(ping.SerializeAsString()), std::nullopt);
    EXPECT_TRUE(transport.datagrams.empty());
}

namespace {

std::string clipboard_frame(std::size_t size, const std::string& mime_type = "text/plain;charset=utf-8") {
    v1::BulkMessage message;
    v1::ClipboardItem& item = *message.mutable_clipboard()->add_items();
    item.set_mime_type(mime_type);
    item.set_data(std::string(size, 'x'));
    return encode_frame(message.SerializeAsString());
}

}  // namespace

TEST_F(LinkSessionTest, BulkDataArrivesInPartsAndAsLargeAsAClipboardMayBe) {
    session.on_stream_bytes(hello_frame());
    const std::string frame = clipboard_frame(max_clipboard_bytes);
    for (std::size_t at = 0; at < frame.size(); at += 70'000) {
        ASSERT_FALSE(session.on_bulk_bytes(std::string_view(frame).substr(at, 70'000)));
    }
    ASSERT_EQ(handler.bulk.size(), 1u);
    EXPECT_EQ(handler.bulk[0].clipboard().items(0).data().size(), max_clipboard_bytes);
}

TEST_F(LinkSessionTest, BulkDataBeforeTheHelloWaitsForIt) {
    ASSERT_FALSE(session.on_bulk_bytes(clipboard_frame(3)));
    EXPECT_TRUE(handler.bulk.empty());
    session.on_stream_bytes(hello_frame());
    ASSERT_EQ(handler.bulk.size(), 1u);
    EXPECT_EQ(handler.ready_when_bulk_arrived, std::vector<bool>{true});
}

TEST_F(LinkSessionTest, RefusesBulkDataThatIsTooLargeOrUnreadable) {
    session.on_stream_bytes(hello_frame());
    EXPECT_EQ(session.on_bulk_bytes(clipboard_frame(LinkSession::max_bulk_message_size))->reason,
              CloseReason::protocol_error);
    LinkSession other{DeviceInfo{"Windows", "0.1.0"}, transport, handler};
    other.on_stream_bytes(hello_frame());
    EXPECT_EQ(other.on_bulk_bytes(encode_frame("\xFF\xFF"))->reason, CloseReason::protocol_error);
}

TEST_F(LinkSessionTest, SendsBulkMessagesOnTheBulkStream) {
    v1::BulkMessage message;
    message.mutable_clipboard()->add_items()->set_data("copied");
    EXPECT_TRUE(send_message(transport, message));
    FrameDecoder decoder(1000);
    const auto frames = decoder.push(transport.bulk);
    ASSERT_EQ(frames.size(), 1u);
    EXPECT_TRUE(transport.stream.empty());
}

TEST(LinkTransport, WithoutABulkStreamNothingIsSent) {
    class StreamOnly final : public LinkTransport {
    public:
        bool send_stream(std::string) override { return true; }
        bool send_datagram(std::string) override { return true; }
    } transport;
    EXPECT_FALSE(send_message(transport, v1::BulkMessage{}));
}

TEST_F(LinkSessionTest, LittleBulkDataMayComeBeforeTheHello) {
    ASSERT_FALSE(session.on_bulk_bytes(clipboard_frame(max_clipboard_bytes)));
    EXPECT_EQ(session.on_bulk_bytes(clipboard_frame(64 * 1024))->reason, CloseReason::protocol_error);
}
