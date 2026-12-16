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

### Shared Windows machines

Windows pipe names are global, and the name contains the user name, which is
not secret. On a PC with several signed-in users, another user could create
`\\.\pipe\edgecross-engine-<you>` first. Your engine would then refuse to
start ("already running"), and your UI would connect to their pipe, which
could show their pairing code. So on Windows the UI uses an engine only after
it proved that it can read `local-api.key` in your settings folder
([`engine.prove`](#engineprove)), which other users cannot. Otherwise it shows
**Engine not running** with the reason. Linux needs no check: the socket lives
in a directory only you can access.

## Protocol

Newline-delimited [JSON-RPC 2.0](https://www.jsonrpc.org/specification): one
JSON object per line, UTF-8. Requests longer than 1 MiB close the connection.

### `engine.status`

```json
→ {"jsonrpc":"2.0","id":1,"method":"engine.status"}
← {"jsonrpc":"2.0","id":1,"result":{"version":"0.0.1","state":"running","setUp":true,
    "link":{"phase":"connected","peer":"Ubuntu"},"pairing":{"state":"idle"},
    "problem":{"kind":"remote-control-denied","device":"other",
               "title":"Ubuntu did not allow remote control","details":"GNOME on Ubuntu asked …",
               "fix":{"label":"Ask Ubuntu again","action":"ask-other-device"}}}}
```

The UI polls this every 2 seconds. No answer within 2 seconds, or a closed
connection, shows **Engine not running**.

| Field | Meaning |
|-------|---------|
| `setUp` | A device is paired |
| `link.phase` | `disconnected`, `connected`, `controlling` or `controlled` |
| `link.peer` | What to call the other device; missing while disconnected |
| `problem` | What keeps the devices from sharing ([problems.md](problems.md)), or `null` |
| `problem.kind` | `connection-lost`, `update-this-device`, `update-other-device`, `remote-control-denied`, `remote-control-stopped`, `remote-control-unavailable`, `capture-blocked`, `cannot-be-controlled`, `not-paired` or `setup`. New kinds may come; show the texts |
| `problem.device` | `this` or `other`: where it happened |
| `problem.fix.action` | `try-again`, `ask-other-device`, `open-pairing`, or `open-link` with `problem.fix.link` |
| `pairing.state` | `idle`, `showing` (with `code`, such as `"123 456"`), `connecting`, `paired` (with `device`) or `failed` |
| `pairing.message` | What went wrong, for the user: why pairing `failed`, or why the code shown changed |

`--api-only` and `--link` engines leave out `setUp`, `link`, `problem` and
`pairing`, and have none of the methods below except `engine.prove`
(`-32601`).

### `problem.fix`

Runs the fix the engine offers for its problem. `open-link` and `open-pairing`
are the UI's job: it opens the link, which must point to EdgeCross's own GitHub
pages, or its pairing screen.

```json
→ {"jsonrpc":"2.0","id":2,"method":"problem.fix","params":{"action":"ask-other-device"}}
← {"jsonrpc":"2.0","id":2,"result":{}}
```

Any other `action` is refused with `-32602`. `--api-only` and `--link` engines
have no such method (`-32601`).

### Pairing

See [pairing.md](pairing.md). Each answers `{}` at once; `engine.status`
reports how pairing goes. Starting one ends the attempt before.

```json
→ {"jsonrpc":"2.0","id":3,"method":"pairing.showCode"}
→ {"jsonrpc":"2.0","id":4,"method":"pairing.enterCode","params":{"address":"192.168.1.20","code":"123 456"}}
→ {"jsonrpc":"2.0","id":5,"method":"pairing.cancel"}
```

`address` is `host`, `host:port`, `[ipv6]:port` or a bare IPv6 address; the
port defaults to 24850. `code` has 6 digits; spaces and dashes are ignored.
Anything else is refused with `-32602` and a sentence for the user, such as
`The code has 6 digits.`

### `devices.list` and `devices.remove`

```json
→ {"jsonrpc":"2.0","id":6,"method":"devices.list"}
← {"jsonrpc":"2.0","id":6,"result":{"devices":[{"id":"3f9a0c1d2e4b5a69","name":"Ubuntu","address":"192.168.1.20:24850","connected":true,"latencyMs":2.3}]}}
→ {"jsonrpc":"2.0","id":7,"method":"devices.remove","params":{"id":"3f9a0c1d2e4b5a69"}}
← {"jsonrpc":"2.0","id":7,"result":{}}
```

The newest paired device comes last. `id` is the start of the SHA-256 of its
certificate. `address` is there only if this device connects to it.
`connected` says whether the link shares with it now; `latencyMs` is the round
trip to it in milliseconds while connected, or `null` if it is not known (not
connected, or a version without `Ping`). An unknown `id` is refused with
`-32602`.

### `devices.nearby`

The PCs that discovery found ([discovery.md](discovery.md)). Starts discovery if
it does not run yet; on Windows, the first time makes the firewall ask, so the
settings app calls it only while it shows the Devices or Pairing screen.

```json
→ {"jsonrpc":"2.0","id":8,"method":"devices.nearby"}
← {"jsonrpc":"2.0","id":8,"result":{"devices":[{"id":"3f9a0c1d2e4b5a69","name":"Ubuntu","ip":"192.168.1.20","address":"192.168.1.20:24850","paired":true,"appVersion":"0.3.0","compatible":true}],"error":null}}
```

`address` is for `pairing.enterCode`; it is missing if the PC does not accept
pairing. `compatible` is false if its link protocol differs, so the two could
pair but not share. `error` is a sentence for the user when discovery cannot
work, such as when port 5353 cannot be used.

### `layout.get` and `layout.set`

The monitor layout for the Layout screen ([layout.md](layout.md)). Only the
background engine answers them.

```json
→ {"jsonrpc":"2.0","id":9,"method":"layout.get"}
← {"jsonrpc":"2.0","id":9,"result":{"devices":[{"name":"Windows","here":true,"connected":false,"monitors":[{"name":"DISPLAY1","width":2560,"height":1600,"widthMm":301,"heightMm":188}]},{"name":"Ubuntu","here":false,"connected":true,"monitors":[]}],"placements":[{"device":"Windows","monitor":"DISPLAY1","x":0,"y":0}],"editedAt":1765787445000,"editedBy":"Windows"}}
→ {"jsonrpc":"2.0","id":10,"method":"layout.set","params":{"placements":[{"device":"Windows","monitor":"DISPLAY1","x":0,"y":0},{"device":"Ubuntu","monitor":"DP-1","x":301,"y":-100}]}}
← {"jsonrpc":"2.0","id":10,"result":{}}
```

- `devices` lists this PC first, then each paired PC. `monitors` is empty for a
  PC whose monitors are not known yet: it was never connected.
- `width` and `height` are pixels; `widthMm` and `heightMm` the visible area.
- Placements are the top-left corners in millimetres. `editedAt` (milliseconds
  since 1970) and `editedBy` are null for a layout never edited.
- `layout.set` saves the layout and shares it. It is refused with `-32602` and
  a sentence for the user if a monitor is placed twice or two monitors overlap.

### `settings.get` and `settings.set`

The Settings screen ([settings.md](settings.md)). Only the background engine
answers them.

```json
→ {"jsonrpc":"2.0","id":11,"method":"settings.get"}
← {"jsonrpc":"2.0","id":11,"result":{"controls":true,"deadCorner":20,"lockKey":"Scroll Lock","lockKeys":["Scroll Lock","Pause","none"],"devices":[{"name":"Windows","here":true,"hotkey":null,"speed":null},{"name":"Ubuntu","here":false,"hotkey":"Ctrl+Alt+2","speed":1}],"autostart":true,"shareClipboard":true,"limits":{"deadCorner":200,"minSpeed":0.25,"maxSpeed":4},"problem":null}}
→ {"jsonrpc":"2.0","id":12,"method":"settings.set","params":{"deadCorner":10,"hotkeys":{"Ubuntu":null},"speeds":{"Ubuntu":1.5}}}
← {"jsonrpc":"2.0","id":12,"result":{}}
```

- `controls` is true on the PC with the keyboard and mouse, where the switching
  options apply. `autostart` is null if it cannot be read. `shareClipboard`
  says whether this PC shares its clipboard ([clipboard.md](clipboard.md)).
- `problem` says why `link.json` cannot be used; the rest are then the defaults.
- Every `settings.set` parameter is optional: `deadCorner`, `lockKey`,
  `hotkeys` (null erases one), `speeds` (1 erases one), `shareClipboard` and
  `autostart`. The
  changes are written to `link.json` and applied at once. A wrong value is
  refused with `-32602` and a sentence for the user, and nothing is saved.

### `diagnostics.export`

Gathers the logs, versions and settings for "Export diagnostics"
([diagnostics.md](diagnostics.md)), with the computer names, addresses and home
folder replaced. The UI adds its own versions and saves the result where the
user chooses.

```json
→ {"jsonrpc":"2.0","id":13,"method":"diagnostics.export"}
← {"jsonrpc":"2.0","id":13,"result":{"format":1,"createdAt":1765787445000,"engine":{"version":"0.1.0","system":"Ubuntu 26.04 LTS"},"pairedDevices":1,"anonymised":"…","files":{"link.json":{"device_name":"this PC"}},"logs":{"engine.log":"2026-12-15T09:30:00.123Z info Connected to PC 1.\n"}}}
```

### `engine.prove`

Shows that the engine runs as the same user (see
[Shared Windows machines](#shared-windows-machines)). The UI sends a random
`nonce` of 32 to 256 characters; the engine answers with the HMAC-SHA-256 of
`EdgeCross local API|<nonce>`, keyed with the 32 bytes whose hex is in
`local-api.key` in the settings folder. The engine makes that file when it
starts, readable only by the user.

```json
→ {"jsonrpc":"2.0","id":8,"method":"engine.prove","params":{"nonce":"5f2c…"}}
← {"jsonrpc":"2.0","id":8,"result":{"proof":"a41e…"}}
```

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
