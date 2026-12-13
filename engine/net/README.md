# engine/net

Device-to-device networking. `QuicLink` connects two devices over QUIC
(`msquic`) with pinned certificates; [docs/link.md](../../docs/link.md) explains
the protocol.

Discovery (mDNS, issue #11) and pairing (issue #10) come later.

The tests run two devices on this machine. A UDP relay between them can "pull
the cable".
