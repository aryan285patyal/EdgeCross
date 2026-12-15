#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "edgecross/core/crypto.hpp"
#include "edgecross/core/frame.hpp"
#include "edgecross/core/link_session.hpp"

namespace edgecross::core {

// Raise this when the exchange changes; pairing needs equal versions.
inline constexpr std::uint32_t pairing_protocol_version = 1;

// A pairing code has 6 digits, so it fits in 20 bits, and each round of the
// exchange settles one bit.
inline constexpr std::uint32_t pairing_code_limit = 1'000'000;
inline constexpr int pairing_rounds = 20;
inline constexpr std::size_t pairing_nonce_size = 16;

// A new random code from 000000 to 999999.
[[nodiscard]] std::uint32_t new_pairing_code();
// "123 456": easier to read out and to type.
[[nodiscard]] std::string format_pairing_code(std::uint32_t code);
// Exactly 6 digits; spaces and dashes between them are ignored.
[[nodiscard]] std::optional<std::uint32_t> parse_pairing_code(std::string_view text);

enum class PairingRole {
    shows_code,   // waits for the other device to connect
    enters_code,  // the user typed the code here; connects to the other device
};

// One attempt to pair over a new connection. Both devices prove that they know
// the same code and that each sees the other's real certificate, so a device
// in between cannot pair with either of them. Neither device ever sends the
// code. Each round, both commit to one bit of it before either reveals the
// nonce that opens the commitment, so a device in between has to guess each
// bit before it can learn it: it succeeds with a chance of 1 in 2^20 per code
// (docs/pairing.md). A code must not be used again after a failed attempt.
//
// Create a new one for every connection. Not thread-safe.
class PairingSession {
public:
    static constexpr std::size_t max_message_size = 4 * 1024;

    // `own_certificate` is the one this device presents and `peer_certificate`
    // the one the connection received (both DER). The protocol_version in
    // `self` is the link's and is not used here.
    PairingSession(PairingRole role, std::uint32_t code, DeviceInfo self, Bytes own_certificate,
                   Bytes peer_certificate, LinkTransport& transport);

    // Sends our hello. Call once, when the stream is open.
    void start();

    // Handles received bytes. If it returns an error, the connection must be
    // closed with that reason and the attempt has failed.
    std::optional<LinkError> on_stream_bytes(std::string_view bytes);

    // Both devices agreed; the other device's certificate can be trusted.
    [[nodiscard]] bool paired() const noexcept { return state_ == State::paired; }
    // What the other device calls itself; empty until it said hello.
    [[nodiscard]] const std::string& peer_name() const noexcept { return peer_name_; }
    [[nodiscard]] const Bytes& peer_certificate() const noexcept { return peer_certificate_; }

private:
    enum class State { hello, commit, reveal, done, paired, failed };

    std::optional<LinkError> on_message(const v1::PairMessage& message);
    std::optional<LinkError> on_hello(const v1::PairHello& hello);
    std::optional<LinkError> on_commit(const v1::PairCommit& commit);
    std::optional<LinkError> on_reveal(const v1::PairReveal& reveal);
    std::optional<LinkError> on_done();

    void send(const v1::PairMessage& message);
    void send_commit();
    void send_reveal();
    void send_done();
    // The commitment to this round's bit by the device in `sender` role.
    [[nodiscard]] Sha256 commitment(PairingRole sender, std::span<const std::uint8_t> nonce) const;
    [[nodiscard]] bool bit() const noexcept;
    LinkError fail(CloseReason reason, std::string message);

    const PairingRole role_;
    const std::uint32_t code_;
    const DeviceInfo self_;
    const Bytes peer_certificate_;
    const Sha256 own_hash_;
    const Sha256 peer_hash_;
    LinkTransport& transport_;
    FrameDecoder decoder_{max_message_size};

    State state_ = State::hello;
    int round_ = 0;
    Bytes nonce_;                   // ours, this round
    std::string peer_commitment_;  // theirs, this round
    bool sent_done_ = false;
    std::string peer_name_;
};

}  // namespace edgecross::core
