# proto

Protobuf definitions for messages between devices (`Hello`, `PointerMotion`,
`Key`, `LayoutUpdate`, ...). Only engines exchange these. See the message
list in [docs/DESIGN.md](../docs/DESIGN.md).

The engine ↔ UI local API is JSON-RPC, documented in [docs/ipc.md](../docs/ipc.md).

Arrives with issue #6.
