#include "edgecross/core/link_session.hpp"

#include <utility>

namespace edgecross::core {

std::string display_name(const DeviceInfo& device) {
    return device.name.empty() ? "the other device" : device.name;
}

std::string describe_peer_close(std::uint64_t code) {
    switch (static_cast<CloseReason>(code)) {
        case CloseReason::normal: return "the other device closed the connection";
        case CloseReason::protocol_error: return "the other device did not understand a message";
        case CloseReason::peer_too_old:
            return "Update EdgeCross on this device: its version is too old for the other device";
        case CloseReason::peer_too_new:
            return "Update EdgeCross on the other device: its version is too old for this device";
        case CloseReason::injection_unavailable: return "the other device cannot take input right now";
        case CloseReason::busy: return "the other device is already connected";
        case CloseReason::overloaded: return "the other device could not keep up with the input";
        case CloseReason::wrong_code: return "the code entered does not match the code shown";
        case CloseReason::unpaired: return "the other device removed the pairing with this device";
    }
    return "the other device closed the connection (code " + std::to_string(code) + ")";
}

void send_message(LinkTransport& transport, const v1::StreamMessage& message) {
    transport.send_stream(encode_frame(message.SerializeAsString()));
}

bool send_message(LinkTransport& transport, const v1::BulkMessage& message) {
    return transport.send_bulk(encode_frame(message.SerializeAsString()));
}

LinkSession::LinkSession(DeviceInfo self, LinkTransport& transport, LinkSessionHandler& handler)
    : self_(std::move(self)), transport_(transport), handler_(handler) {}

void LinkSession::start() {
    v1::StreamMessage message;
    v1::Hello& hello = *message.mutable_hello();
    hello.set_protocol_version(self_.protocol_version);
    hello.set_app_version(self_.app_version);
    hello.set_device_name(self_.name);
    send_message(transport_, message);
}

std::optional<LinkError> LinkSession::on_stream_bytes(std::string_view bytes) {
    if (state_ == State::failed) return LinkError{CloseReason::protocol_error, "the connection already failed", {}};

    for (const std::string& frame : decoder_.push(bytes)) {
        v1::StreamMessage message;
        if (!message.ParseFromString(frame)) {
            return fail(CloseReason::protocol_error, "the other device sent an unreadable message");
        }
        if (state_ == State::waiting_for_hello) {
            if (auto error = on_hello(message)) return error;
        } else if (message.has_hello()) {
            return fail(CloseReason::protocol_error, "the other device said hello twice");
        } else if (message.message_case() != v1::StreamMessage::MESSAGE_NOT_SET) {
            handler_.on_message(message);
        }
        // MESSAGE_NOT_SET: a kind of message added after this version. Adding
        // one that cannot be skipped raises link_protocol_version.
    }
    if (decoder_.overflowed()) {
        return fail(CloseReason::protocol_error, "the other device sent a message that is too large");
    }
    return std::nullopt;
}

std::optional<LinkError> LinkSession::on_bulk_bytes(std::string_view bytes) {
    if (state_ == State::failed) return LinkError{CloseReason::protocol_error, "the connection already failed", {}};

    for (const std::string& frame : bulk_decoder_.push(bytes)) {
        v1::BulkMessage message;
        if (!message.ParseFromString(frame)) {
            return fail(CloseReason::protocol_error, "the other device sent unreadable data");
        }
        if (message.message_case() == v1::BulkMessage::MESSAGE_NOT_SET) continue;  // added after this version
        if (state_ == State::ready) {
            handler_.on_message(message);
        } else if (early_bulk_bytes_ + frame.size() > max_bulk_message_size) {
            // Only a little can overtake the Hello; more is no peer of ours.
            return fail(CloseReason::protocol_error, "the other device sent too much data before saying hello");
        } else {
            early_bulk_bytes_ += frame.size();
            early_bulk_.push_back(std::move(message));
        }
    }
    if (bulk_decoder_.overflowed()) {
        return fail(CloseReason::protocol_error, "the other device sent data that is too large");
    }
    return std::nullopt;
}

std::optional<std::uint64_t> LinkSession::on_datagram(std::string_view bytes) {
    if (state_ != State::ready) return std::nullopt;
    v1::DatagramMessage message;
    if (!message.ParseFromString(bytes)) return std::nullopt;
    if (message.has_ping()) {
        v1::DatagramMessage pong;
        pong.mutable_pong()->set_sent_us(message.ping().sent_us());
        transport_.send_datagram(pong.SerializeAsString());
    } else if (message.has_pong()) {
        return message.pong().sent_us();
    } else {
        handler_.on_message(message);
    }
    return std::nullopt;
}

std::optional<LinkError> LinkSession::on_hello(const v1::StreamMessage& message) {
    if (!message.has_hello()) {
        return fail(CloseReason::protocol_error, "the other device did not say hello first");
    }
    const v1::Hello& hello = message.hello();
    if (hello.protocol_version() != self_.protocol_version) {
        const std::string peer = display_name({hello.device_name(), hello.app_version()});
        const bool peer_is_older = hello.protocol_version() < self_.protocol_version;
        LinkError error = fail(peer_is_older ? CloseReason::peer_too_old : CloseReason::peer_too_new,
                               "Update EdgeCross on " + (peer_is_older ? peer : std::string("this device")) + ": " +
                                   peer + " has version " + hello.app_version() + " and this device has version " +
                                   self_.app_version + ", which do not work together");
        error.peer = hello.device_name();
        return error;
    }
    state_ = State::ready;
    handler_.on_ready({hello.device_name(), hello.app_version(), hello.protocol_version()});
    for (const v1::BulkMessage& early : std::exchange(early_bulk_, {})) handler_.on_message(early);
    return std::nullopt;
}

LinkError LinkSession::fail(CloseReason reason, std::string message) {
    state_ = State::failed;
    return {reason, std::move(message), {}};
}

}  // namespace edgecross::core
