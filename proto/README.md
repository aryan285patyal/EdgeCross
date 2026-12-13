# proto

Protobuf definitions for messages between devices. Only engines exchange
these; `CMakeLists.txt` builds them into the `edgecross::proto` C++ library.
[docs/link.md](../docs/link.md) explains how they are used.

The engine ↔ UI local API is JSON-RPC, documented in [docs/ipc.md](../docs/ipc.md).

When changing a message:

- Adding a field is fine. Never reuse or renumber one.
- If older versions would misbehave, raise `link_protocol_version` in
  `engine/core/include/edgecross/core/link_session.hpp`.
- `Hello` may only gain fields, never lose or change one: every version has to
  understand every other version's.
