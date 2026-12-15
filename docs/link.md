# The link between two PCs

The Windows PC's keyboard and mouse control the Ubuntu PC over an encrypted
connection (issue #6). Push the cursor past a screen edge and it appears on the
other PC (issue #7). The PCs must be paired first ([pairing.md](pairing.md)).
Where the monitors stand is set on the Layout screen ([layout.md](layout.md)).

## Trying it

You need the engine on both PCs ([building](../README.md#building)).

### 1. Start both

```sh
build/linux/engine/app/edgecross-engine
```

```powershell
build\windows\engine\app\Release\edgecross-engine.exe
```

Each shows a tray icon ([background-engine.md](background-engine.md)). If
Ubuntu's firewall is on, allow the port: `sudo ufw allow 24850/udp`.

### 2. Pair them

Pair the PCs once with a 6-digit code ([pairing.md](pairing.md)). Afterwards
they connect by themselves, also after restarts.

### 3. Control Ubuntu

When the Windows tray says it is connected to Ubuntu, press **Ctrl+Alt+F12** to
control the Ubuntu PC, and again to come back.

Both PCs must run the same version of EdgeCross. If they cannot work together,
they say which one to update.

### 4. Describe the monitor layout

To switch at screen edges, arrange the monitors on the **Layout** screen of the
settings app ([layout.md](layout.md)). That is all most setups need; the rest
of this step is the older way, a layout written in a file, which is used only
while the Layout screen has none.

When the PCs connect, the Windows engine prints the monitors' names and sizes:

```
Monitors of Windows: DISPLAY1 (301 x 188 mm).
Monitors of Ubuntu: DP-1 (597 x 336 mm).
```

Add a `layout` to `link.json` in the **Windows** PC's settings folder
([pairing.md](pairing.md#files)) with the top-left corner of each monitor, in
millimetres. `x` goes right and `y` goes down. This puts Ubuntu's
monitor directly to the right of the laptop, 100 mm higher:

```json
{
  "device_name": "Windows",
  "layout": {
    "monitors": [
      { "device": "Windows", "monitor": "DISPLAY1", "x": 0, "y": 0 },
      { "device": "Ubuntu", "monitor": "DP-1", "x": 301, "y": -100 }
    ]
  },
  "hotkeys": { "Windows": "Ctrl+Alt+1", "Ubuntu": "Ctrl+Alt+2" }
}
```

- `device` is the name of each PC, as the Devices screen shows it: its host
  name, or the `device_name` in its own `link.json`. The two must differ.
- Monitors must touch to connect: here 301 is the laptop's width. A gap of up
  to 1 mm still counts, and overlapping is an error. For a monitor on the left
  or on top, use a negative `x` or `y` equal to its own width or height.
- `dead_corner` (optional, next to `monitors`): how many pixels at both ends of
  an edge never switch. The default is 20; 0 turns it off.
- `hotkeys` (optional) jump straight to one PC: Ctrl, Alt, Shift or Win plus a
  letter, a digit or F1 to F24. Each needs its own last key, and F12 is taken:
  Ctrl+Alt+F12 always works.

Restart the engine after changing the file by hand. If something does not fit,
it says what when the PCs connect, and the hotkeys still work. `dead_corner` and
`hotkeys` also apply to a layout made on the Layout screen. The Settings screen
changes `dead_corner`, `hotkeys`, the lock key and the pointer speed without a
restart ([settings.md](settings.md)).

### What to check

`python tools/latency.py` measures the delay, also across your network
([testing.md](testing.md#delay)).

- [ ] Moving, clicking, dragging, scrolling and typing on Ubuntu feel immediate.
- [ ] A touchpad or high-resolution wheel scrolls smoothly.
- [ ] Hold Shift, press Ctrl+Alt+F12 to come back, then type on Ubuntu's own
      keyboard or come again: Shift is not stuck.
- [ ] While controlling Ubuntu, unplug its network: after about a second the
      cursor is back on Windows. Plug it in again: the PCs reconnect.
- [ ] While controlling Ubuntu, stop sharing from GNOME's top bar: the cursor
      is back on Windows.

With a layout:

- [ ] Push the cursor past the shared edge, both ways. It appears at the same
      height above the desk and moves at the same speed.
- [ ] The other edges, and the last 20 pixels of the shared one, do not switch.
- [ ] Hold Shift while crossing back to Windows, then release it: Shift is not
      stuck on either PC.
- [ ] Drag a window against the shared edge: it does not switch until you let
      go.
- [ ] Press Scroll Lock: the cursor stays on its PC. Press it again: it can
      cross.
- [ ] The jump hotkeys go to the right PC, and returning puts the cursor back
      where it was.

## Without pairing: link files

For development and tests, `--link <file>` runs the link from a **link file**,
with certificates made and exchanged by hand, without pairing and without a
tray icon. [testing.md](testing.md) runs two engines on one PC this way. You
need `openssl` (included in Ubuntu and in Git for Windows: use Git Bash).

### Make a certificate on each PC

On Ubuntu:

```sh
mkdir -p ~/.config/edgecross && cd ~/.config/edgecross
(umask 077; openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes \
  -days 3650 -subj "/CN=EdgeCross" -keyout device.key -out device.crt)
```

On Windows, in Git Bash:

```sh
mkdir -p "$APPDATA/EdgeCross" && cd "$APPDATA/EdgeCross"
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes \
  -days 3650 -subj "//CN=EdgeCross" -keyout device.key -out device.crt
```

`device.key` is secret: whoever has the Windows key can control the Ubuntu PC.
It never leaves its PC.

### Exchange the certificates

Copy each PC's `device.crt` (never `device.key`) to the other one and name it
`peer.crt` there, next to its own files. Use a way you trust, such as a USB
stick: a swapped certificate would let someone else in.

### Write a link file on each PC

Ubuntu, `~/.config/edgecross/link.json`:

```json
{
  "device_name": "Ubuntu",
  "listen": 24850,
  "certificate": "device.crt",
  "private_key": "device.key",
  "peer_certificate": "peer.crt"
}
```

Windows, `%APPDATA%\EdgeCross\link.json`, with the Ubuntu PC's address
(`hostname -I` shows it there):

```json
{
  "device_name": "Windows",
  "connect": "192.168.1.20:24850",
  "certificate": "device.crt",
  "private_key": "device.key",
  "peer_certificate": "peer.crt"
}
```

Relative paths start at the link file's folder. `connect` takes an IP address
or host name; without a port it uses 24850.

### Start both

```sh
edgecross-engine --link ~/.config/edgecross/link.json
```

Ctrl+C stops the engine; on Windows only while you control the Windows PC,
because otherwise Ubuntu receives it. The `layout` and `hotkeys` above work in
the Windows link file too. Do not keep a link file named `link.json` in the
settings folder: the background engine reads only settings from there.

## How it works

- **Transport.** QUIC over UDP (`msquic`), always encrypted with TLS 1.3.
  `engine/net` only moves bytes and reports events; the decisions are in
  `engine/core`, which the tests run without a network.
- **Certificates.** Each PC presents its self-signed certificate and accepts
  only those of the PCs it is paired with ([pairing.md](pairing.md)), or the
  `peer_certificate` of a link file. Names and expiry dates do not matter, only
  that it is the same certificate and that the other PC has its key. A missing
  or different certificate ends the connection before any data is exchanged, in
  both directions.
- **Why OpenSSL on Windows.** msquic would use Windows' own TLS (Schannel),
  which cannot read PEM key files. EdgeCross builds it with OpenSSL on both
  systems (vcpkg's `0-rtt` feature), so both handle the same files. 0-RTT
  itself is not used: it would let an attacker replay input.
- **Messages** are Protobuf ([peer.proto](../proto/edgecross/v1/peer.proto)).
  - Everything except motion goes over one reliable stream, each message
    preceded by its length (4 bytes, big-endian).
  - Pointer motion goes in datagrams, which are never sent again when lost.
    Each carries the pointer's exact position or, without a layout, the
    **total** movement since control started. So the next one makes up for a
    lost one, and late ones are ignored.
  - Clicks and scrolls repeat the position or totals, so they happen in the
    right place even if the motion before them was lost.
  - `Ping` and `Pong` datagrams measure the round trip once a second
    ([discovery.md](discovery.md#latency)).
  - Large data, such as the clipboard ([clipboard.md](clipboard.md)), goes on
    a unidirectional **bulk stream** that each PC opens when it first sends
    some. It has the lowest priority, so keys and clicks overtake it, and a
    message on it may be as large as 10 MB plus 64 KiB; on the other stream the
    limit is 64 KiB.
- **Layout.** All monitors are on one canvas measured in **millimetres**, so a
  cursor keeps its physical height when it crosses, whatever the resolutions and
  scaling. Each PC reports its own monitors when the PCs connect, and again
  whenever they change ([layout.md](layout.md#monitors-that-change)). A size that
  makes no sense (none, or only an aspect ratio) is worked out from the pixels.
  Both PCs share one layout, sent in `LayoutUpdate` messages
  ([layout.md](layout.md#how-it-works)).
- **Switching** is decided on the Windows PC, inside the mouse hook. While you
  control Ubuntu it keeps a **virtual cursor** on the canvas and sends exact
  positions instead of totals (D30). If GNOME offers no absolute pointer, or
  there is no layout, it sends the totals.
  - A movement crosses where it meets the edge. Where no monitor touches, the
    cursor slides along the edge.
  - Edges do not switch while a mouse button is held, so a drag never ends
    halfway.
  - **Scroll Lock** keeps the cursor on the current PC; it can still move
    between that PC's own monitors, and hotkeys still switch. Scroll Lock is
    never sent to Ubuntu, so its light on the keyboard always shows the lock.
  - Coming back over an edge puts the cursor where it crossed. A hotkey or a
    lost connection puts it back where it was.
- **Version check.** The first message in each direction is `Hello`, with the
  protocol version. If the versions differ, the PCs disconnect and say which
  one to update. Nothing else is accepted before it.
- **No stuck keys.** The receiving PC remembers what is held down. It releases
  everything when control ends, when the connection ends for any reason, and
  when it stops.
- **Lost connections.** The PCs exchange a sign of life every 250 ms. After
  1 second of silence both treat the connection as lost: Windows takes control
  back, and Ubuntu releases all keys. The hotkey does nothing until the PCs are
  connected again; Windows tries every 2 seconds.
- **Overload.** If one PC cannot keep up and an event would be lost, the
  connection is closed instead, because a lost key release would leave the key
  stuck.
- **Logs** never say which keys were pressed (D26).

## Limits for now

- Only Windows can control, and only Ubuntu can be controlled.
- The layout connects two PCs. More than two come later (D22).
- Without a layout Ubuntu receives movement amounts, so GNOME may apply its own
  pointer acceleration on top of Windows'.
