# Engine ↔ UI local API

The UI talks to `edgecross-engine` over a local connection. Nothing is exposed
on the network.

## Transport

| OS | Endpoint | Protection |
|----|----------|------------|
| Windows | Named pipe `\\.\pipe\edgecross-engine-<user>` | `PIPE_REJECT_REMOTE_CLIENTS`; access list allows only the current user and SYSTEM; `FILE_FLAG_FIRST_PIPE_INSTANCE` stops a second engine from taking the name |
| Linux | Unix socket `$XDG_RUNTIME_DIR/edgecross/engine.sock` (fallback `/tmp/edgecross-<uid>/engine.sock`) | Directory must be owned by the user with mode `0700`; socket is `0600`; an `flock`ed `engine.lock` guarantees a single engine |

`<user>` is the Windows user name with every character except ASCII letters,
digits, `.`, `_` and `-` replaced by `_` (one `_` per UTF-16 code unit).

The rule is implemented twice and must stay identical:
`engine/ipc/src/endpoint.cpp` and `ui/src/main/endpoint.ts`. Both have the same
test cases.

Both sides accept an override for development and tests:
`edgecross-engine --endpoint <path>` and `EDGECROSS_ENDPOINT=<path>` for the UI.
With `--api-only` the engine shows no tray icon and runs no link, so tests never
touch the real keyboard and mouse.

### Known limitation: shared Windows machines

Windows pipe names are global, and the name contains the user name, which is
not secret. On a PC with several signed-in users, another user could create
`\\.\pipe\edgecross-engine-<you>` first. Your engine would then refuse to
start ("already running"), and your UI would connect to their pipe. Before the
local API carries anything sensitive (pairing codes, settings), the UI must
check that the pipe's server process runs as the same user
(`GetNamedPipeServerProcessId` + token SID). Linux is not affected: the socket
lives in a directory only you can access.

## Protocol

Newline-delimited [JSON-RPC 2.0](https://www.jsonrpc.org/specification): one
JSON object per line, UTF-8. Requests longer than 1 MiB close the connection.

### `engine.status`

```json
→ {"jsonrpc":"2.0","id":1,"method":"engine.status"}
← {"jsonrpc":"2.0","id":1,"result":{"version":"0.0.1","state":"running","setUp":true,
    "link":{"phase":"connected","peer":"Ubuntu"},
    "problem":{"kind":"remote-control-denied","device":"other",
               "title":"Ubuntu did not allow remote control","details":"GNOME on Ubuntu asked …",
               "fix":{"label":"Ask Ubuntu again","action":"ask-other-device"}}}}
```

The UI polls this every 2 seconds. No answer within 2 seconds, or a closed
connection, shows **Engine not running**.

| Field | Meaning |
|-------|---------|
| `setUp` | There is a link file to run |
| `link.phase` | `disconnected`, `connected`, `controlling` or `controlled` |
| `link.peer` | What to call the other device; missing while disconnected |
| `problem` | What keeps the devices from sharing ([problems.md](problems.md)), or `null` |
| `problem.kind` | `connection-lost`, `update-this-device`, `update-other-device`, `remote-control-denied`, `remote-control-stopped`, `remote-control-unavailable`, `capture-blocked`, `cannot-be-controlled` or `setup`. New kinds may come; show the texts |
| `problem.device` | `this` or `other`: where it happened |
| `problem.fix.action` | `try-again`, `ask-other-device`, or `open-link` with `problem.fix.link` |

`--api-only` and `--link` engines leave out `setUp`, `link` and `problem`.

### `problem.fix`

Runs the fix the engine offers for its problem. `open-link` is the UI's job: it
opens the link, which must point to EdgeCross's own GitHub pages.

```json
→ {"jsonrpc":"2.0","id":2,"method":"problem.fix","params":{"action":"ask-other-device"}}
← {"jsonrpc":"2.0","id":2,"result":{}}
```

Any other `action` is refused with `-32602`. `--api-only` and `--link` engines
have no such method (`-32601`).

### Errors

Standard JSON-RPC codes: `-32700` parse error, `-32600` invalid request,
`-32601` method not found, `-32602` invalid params, `-32603` internal error.

## Engine exit codes

| Code | Meaning |
|------|---------|
| 0 | Stopped normally (*Quit* in the tray, Ctrl+C, SIGINT, SIGTERM, the end of the session) |
| 1 | Error |
| 2 | Another engine already owns the endpoint (also with `--link`) |
| 3 | `--inject-test`, `--link` on Linux: the remote control prompt was declined or not answered |
| 4 | `--inject-test`, `--link` on Linux: remote control was stopped from GNOME |
| 5 | `--inject-test`, `--link` on Linux: no portal, EIS connection or input devices |
| 64 | Bad command-line arguments |
