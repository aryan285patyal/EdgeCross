#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "edgecross/core/clipboard.hpp"
#include "edgecross/core/frame.hpp"
#include "edgecross/v1/peer.pb.h"

namespace edgecross::core {

// Raise this when older versions would misbehave with the new messages.
inline constexpr std::uint32_t link_protocol_version = 3;

struct DeviceInfo {
    std::string name;
    std::string app_version;
    std::uint32_t protocol_version = link_protocol_version;
};

// What to call the device in messages to the user.
[[nodiscard]] std::string display_name(const DeviceInfo& device);

// Why a side closed the link. Sent to the other device as the QUIC
// application error code, so the numbers must not change.
enum class CloseReason : std::uint64_t {
    normal = 0,
    protocol_error = 1,         // received something that makes no sense
    peer_too_old = 2,           // the other device must be updated to work with this one
    injection_unavailable = 3,  // the controlled device cannot produce input (any more)
    busy = 4,                   // the device is already connected
    overloaded = 5,             // the device could not keep up with the input
    peer_too_new = 6,           // this device must be updated to work with the other one
    wrong_code = 7,             // pairing: the codes on the two devices differ
    unpaired = 8,               // the device removed the pairing with the other one
};

// A sentence for the user about a close the *other* device asked for.
[[nodiscard]] std::string describe_peer_close(std::uint64_t code);

// Sends bytes to the other device. All return false when there is no
// connection; a datagram may also be lost on the way.
class LinkTransport {
public:
    virtual ~LinkTransport() = default;
    virtual bool send_stream(std::string bytes) = 0;
    virtual bool send_datagram(std::string bytes) = 0;
    // Large data, on a stream of its own that gives way to the other one, so
    // that it never holds up the keys. Transports without one return false.
    virtual bool send_bulk(std::string bytes) {
        (void)bytes;
        return false;
    }
};

// Sends one message, in the format LinkSession reads.
void send_message(LinkTransport& transport, const v1::StreamMessage& message);
bool send_message(LinkTransport& transport, const v1::BulkMessage& message);

// Receives what a LinkSession lets through.
class LinkSessionHandler {
public:
    virtual ~LinkSessionHandler() = default;
    // The other device said Hello and its version works with ours.
    virtual void on_ready(const DeviceInfo& peer) = 0;
    virtual void on_message(const v1::StreamMessage& message) = 0;
    virtual void on_message(const v1::DatagramMessage& message) = 0;
    virtual void on_message(const v1::BulkMessage& message) { (void)message; }
};

struct LinkError {
    CloseReason reason;
    std::string message;  // for the user
    std::string peer;     // what the other device calls itself, if it said so
};

// One connection with the other device: says Hello, checks the other side's
// version, and then turns bytes into messages. Create a new one for every
// connection. Not thread-safe.
class LinkSession {
public:
    static constexpr std::size_t max_message_size = 64 * 1024;
    // The largest clipboard, and room for the message around it.
    static constexpr std::size_t max_bulk_message_size = max_clipboard_bytes + 64 * 1024;

    LinkSession(DeviceInfo self, LinkTransport& transport, LinkSessionHandler& handler);

    // Sends our Hello. Call once, when the stream is open.
    void start();

    // Handles received bytes. If it returns an error, the connection must be
    // closed with that reason and nothing more is handled.
    std::optional<LinkError> on_stream_bytes(std::string_view bytes);
    // The same for the other device's bulk stream. It may overtake the stream
    // with the Hello, so messages before it wait for it.
    std::optional<LinkError> on_bulk_bytes(std::string_view bytes);
    // Datagrams before the handshake and unreadable ones are ignored: they
    // can overtake the stream, and losing one is normal. Answers a Ping by
    // itself, and returns the number in a Pong instead of passing it on.
    std::optional<std::uint64_t> on_datagram(std::string_view bytes);

    [[nodiscard]] bool ready() const noexcept { return state_ == State::ready; }

private:
    enum class State { waiting_for_hello, ready, failed };

    std::optional<LinkError> on_hello(const v1::StreamMessage& message);
    LinkError fail(CloseReason reason, std::string message);

    DeviceInfo self_;
    LinkTransport& transport_;
    LinkSessionHandler& handler_;
    FrameDecoder decoder_{max_message_size};
    FrameDecoder bulk_decoder_{max_bulk_message_size};
    std::vector<v1::BulkMessage> early_bulk_;  // before the Hello
    std::size_t early_bulk_bytes_ = 0;
    State state_ = State::waiting_for_hello;
};

}  // namespace edgecross::core
