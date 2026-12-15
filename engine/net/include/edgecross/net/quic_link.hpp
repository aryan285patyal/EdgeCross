#pragma once

#include <functional>
#include <memory>
#include <string>

#include "edgecross/core/link_config.hpp"
#include "edgecross/core/peer_link.hpp"

namespace edgecross::net {

// The connection to the other device over QUIC (msquic).
//
// Both devices present a self-signed certificate, and each accepts only the
// certificates in its LinkConfig ("pinning"): the other device must prove it
// has the matching private key before any data is exchanged. A pairing link
// accepts any certificate, so that pairing can check it.
//
// Messages use one stream that the connecting side opens; pointer motion uses
// QUIC datagrams. Bulk data such as the clipboard goes on a unidirectional
// stream that each side opens when it first sends some, and that gives way to
// the messages.
class QuicLink final : public core::PeerLink {
public:
    // Called on msquic's threads, one event at a time. It must return quickly
    // and must not call the QuicLink.
    using EventHandler = std::function<void(core::LinkEvent)>;

    enum class Purpose {
        link,     // the connection that shares input
        pairing,  // a separate protocol (ALPN) on the same port
    };

    // Loads the certificates, and starts listening if config.role is ListenOn.
    // Throws std::runtime_error with a message for the user.
    QuicLink(const core::LinkConfig& config, EventHandler on_event, Purpose purpose = Purpose::link);
    // Closes everything; no events come afterwards.
    ~QuicLink() override;

    QuicLink(const QuicLink&) = delete;
    QuicLink& operator=(const QuicLink&) = delete;

    // For ConnectTo: starts one attempt to connect, which ends in LinkOpened
    // or LinkClosed. Does nothing while active().
    void connect();
    // A connection is open or being set up. False once LinkClosed was reported.
    [[nodiscard]] bool active() const;

    // Thread-safe.
    bool send_stream(std::string bytes) override;
    bool send_datagram(std::string bytes) override;
    bool send_bulk(std::string bytes) override;
    void close(core::CloseReason reason) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace edgecross::net
