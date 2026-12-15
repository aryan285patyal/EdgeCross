# engine/net

Device-to-device networking. `QuicLink` connects two devices over QUIC
(`msquic`) with pinned certificates; [docs/link.md](../../docs/link.md) explains
the protocol.

`MulticastSocket` sends and receives the mDNS packets of discovery
([docs/discovery.md](../../docs/discovery.md)); engine/core builds and reads
them. Pairing is in [docs/pairing.md](../../docs/pairing.md).

The tests run two devices on this machine. A UDP relay between them can "pull
the cable".
