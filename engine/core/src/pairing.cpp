#include "edgecross/core/pairing.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace edgecross::core {

namespace {

constexpr std::string_view commitment_label = "EdgeCross pairing 1";

std::uint8_t role_byte(PairingRole role) { return role == PairingRole::shows_code ? 'S' : 'E'; }

PairingRole other(PairingRole role) {
    return role == PairingRole::shows_code ? PairingRole::enters_code : PairingRole::shows_code;
}

std::span<const std::uint8_t> as_bytes(std::string_view text) {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

}  // namespace

std::uint32_t new_pairing_code() {
    // Rejection sampling, so every code is equally likely.
    constexpr std::uint32_t usable = (0xFFFFFFFFu / pairing_code_limit) * pairing_code_limit;
    while (true) {
        const Bytes bytes = random_bytes(4);
        std::uint32_t value = 0;
        for (const std::uint8_t byte : bytes) value = value << 8 | byte;
        if (value < usable) return value % pairing_code_limit;
    }
}

std::string format_pairing_code(std::uint32_t code) {
    std::string digits = std::to_string(code % pairing_code_limit);
    digits.insert(0, 6 - digits.size(), '0');
    return digits.substr(0, 3) + " " + digits.substr(3);
}

std::optional<std::uint32_t> parse_pairing_code(std::string_view text) {
    std::uint32_t code = 0;
    int digits = 0;
    for (const char c : text) {
        if (c == ' ' || c == '-') continue;
        if (c < '0' || c > '9' || ++digits > 6) return std::nullopt;
        code = code * 10 + static_cast<std::uint32_t>(c - '0');
    }
    if (digits != 6) return std::nullopt;
    return code;
}

PairingSession::PairingSession(PairingRole role, std::uint32_t code, DeviceInfo self, Bytes own_certificate,
                               Bytes peer_certificate, LinkTransport& transport)
    : role_(role), code_(code), self_(std::move(self)), peer_certificate_(std::move(peer_certificate)),
      own_hash_(sha256(own_certificate)), peer_hash_(sha256(peer_certificate_)), transport_(transport) {}

void PairingSession::start() {
    v1::PairMessage message;
    v1::PairHello& hello = *message.mutable_hello();
    hello.set_pairing_version(pairing_protocol_version);
    hello.set_app_version(self_.app_version);
    hello.set_device_name(self_.name);
    send(message);
}

std::optional<LinkError> PairingSession::on_stream_bytes(std::string_view bytes) {
    if (state_ == State::failed) return LinkError{CloseReason::protocol_error, "pairing already failed", {}};
    for (const std::string& frame : decoder_.push(bytes)) {
        v1::PairMessage message;
        if (!message.ParseFromString(frame)) {
            return fail(CloseReason::protocol_error, "the other device sent an unreadable message");
        }
        if (auto error = on_message(message)) return error;
    }
    if (decoder_.overflowed()) {
        return fail(CloseReason::protocol_error, "the other device sent a message that is too large");
    }
    return std::nullopt;
}

std::optional<LinkError> PairingSession::on_message(const v1::PairMessage& message) {
    switch (message.message_case()) {
        case v1::PairMessage::kHello:
            if (state_ == State::hello) return on_hello(message.hello());
            break;
        case v1::PairMessage::kCommit:
            if (state_ == State::commit) return on_commit(message.commit());
            break;
        case v1::PairMessage::kReveal:
            if (state_ == State::reveal) return on_reveal(message.reveal());
            break;
        case v1::PairMessage::kDone:
            if (state_ == State::done) return on_done();
            break;
        case v1::PairMessage::MESSAGE_NOT_SET: break;
    }
    return fail(CloseReason::protocol_error, "the other device broke the order of the pairing messages");
}

std::optional<LinkError> PairingSession::on_hello(const v1::PairHello& hello) {
    peer_name_ = hello.device_name();
    if (hello.pairing_version() != pairing_protocol_version) {
        const std::string peer = display_name({hello.device_name(), hello.app_version()});
        const bool peer_is_older = hello.pairing_version() < pairing_protocol_version;
        LinkError error = fail(peer_is_older ? CloseReason::peer_too_old : CloseReason::peer_too_new,
                               "Update EdgeCross on " + (peer_is_older ? peer : std::string("this device")) + ": " +
                                   peer + " has version " + hello.app_version() + " and this device has version " +
                                   self_.app_version + ", which cannot pair");
        error.peer = hello.device_name();
        return error;
    }
    state_ = State::commit;
    if (role_ == PairingRole::enters_code) send_commit();  // goes first in every round
    return std::nullopt;
}

std::optional<LinkError> PairingSession::on_commit(const v1::PairCommit& commit) {
    if (commit.commitment().size() != std::tuple_size_v<Sha256>) {
        return fail(CloseReason::protocol_error, "the other device sent a broken commitment");
    }
    peer_commitment_ = commit.commitment();
    if (role_ == PairingRole::shows_code) {
        send_commit();
    } else {
        send_reveal();  // both are committed now
    }
    state_ = State::reveal;
    return std::nullopt;
}

std::optional<LinkError> PairingSession::on_reveal(const v1::PairReveal& reveal) {
    if (reveal.nonce().size() != pairing_nonce_size) {
        return fail(CloseReason::protocol_error, "the other device sent a broken nonce");
    }
    const Sha256 expected = commitment(other(role_), as_bytes(reveal.nonce()));
    if (!equal_in_constant_time(expected, as_bytes(peer_commitment_))) {
        LinkError error = fail(CloseReason::wrong_code, "the code entered does not match the code shown");
        error.peer = peer_name_;
        return error;
    }
    if (role_ == PairingRole::shows_code) send_reveal();
    ++round_;
    if (round_ < pairing_rounds) {
        state_ = State::commit;
        if (role_ == PairingRole::enters_code) send_commit();
    } else {
        state_ = State::done;
        if (role_ == PairingRole::enters_code) send_done();
    }
    return std::nullopt;
}

std::optional<LinkError> PairingSession::on_done() {
    if (!sent_done_) send_done();
    state_ = State::paired;
    return std::nullopt;
}

void PairingSession::send(const v1::PairMessage& message) {
    transport_.send_stream(encode_frame(message.SerializeAsString()));
}

void PairingSession::send_commit() {
    nonce_ = random_bytes(pairing_nonce_size);
    const Sha256 value = commitment(role_, nonce_);
    v1::PairMessage message;
    message.mutable_commit()->set_commitment(value.data(), value.size());
    send(message);
}

void PairingSession::send_reveal() {
    v1::PairMessage message;
    message.mutable_reveal()->set_nonce(nonce_.data(), nonce_.size());
    send(message);
}

void PairingSession::send_done() {
    sent_done_ = true;
    v1::PairMessage message;
    message.mutable_done();
    send(message);
}

// HMAC(nonce, label | sender role | sender's certificate | receiver's
// certificate | round | bit). Each device puts in the certificates it sees, so
// the commitments match only if nobody is in between.
Sha256 PairingSession::commitment(PairingRole sender, std::span<const std::uint8_t> nonce) const {
    const bool own = sender == role_;
    const Sha256& sender_hash = own ? own_hash_ : peer_hash_;
    const Sha256& receiver_hash = own ? peer_hash_ : own_hash_;
    std::array<std::uint8_t, commitment_label.size() + 1 + 2 * std::tuple_size_v<Sha256> + 2> data{};
    auto out = std::copy(commitment_label.begin(), commitment_label.end(), data.begin());
    *out++ = role_byte(sender);
    out = std::copy(sender_hash.begin(), sender_hash.end(), out);
    out = std::copy(receiver_hash.begin(), receiver_hash.end(), out);
    *out++ = static_cast<std::uint8_t>(round_);
    *out = bit() ? 1 : 0;
    return hmac_sha256(nonce, data);
}

bool PairingSession::bit() const noexcept { return (code_ >> round_ & 1u) != 0; }

LinkError PairingSession::fail(CloseReason reason, std::string message) {
    state_ = State::failed;
    return {reason, std::move(message), {}};
}

}  // namespace edgecross::core
