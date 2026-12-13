# The link between two PCs

This is the first end-to-end path (issue #6): the Windows PC's keyboard and
mouse control the Ubuntu PC over an encrypted connection. For now each PC reads
the other's address and certificate from a **link file**. Pairing (issue #10)
and discovery (issue #11) will replace it.

## Trying it

You need the engine on both PCs ([building](../README.md#building)) and
`openssl` (included in Ubuntu and in Git for Windows: use Git Bash).

### 1. Make a certificate on each PC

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

### 2. Exchange the certificates

Copy each PC's `device.crt` (never `device.key`) to the other one and name it
`peer.crt` there, next to its own files. Use a way you trust, such as a USB
stick: a swapped certificate would let someone else in.

### 3. Write a link file on each PC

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

### 4. Start both

Ubuntu first. If its firewall is on, allow the port:
`sudo ufw allow 24850/udp`.

```sh
build/linux/engine/app/edgecross-engine --link ~/.config/edgecross/link.json
```

```powershell
build\windows\engine\app\Release\edgecross-engine.exe --link $env:APPDATA\EdgeCross\link.json
```

When Windows prints *Connected to Ubuntu*, press **Ctrl+Alt+F12** to control
the Ubuntu PC, and again to come back. Ctrl+C stops the engine; on Windows only
while you control the Windows PC, because otherwise Ubuntu receives it.

### What to check

- [ ] Moving, clicking, dragging, scrolling and typing on Ubuntu feel immediate.
- [ ] A touchpad or high-resolution wheel scrolls smoothly.
- [ ] Hold Shift, press Ctrl+Alt+F12 to come back, then type on Ubuntu's own
      keyboard or come again: Shift is not stuck.
- [ ] While controlling Ubuntu, unplug its network: after about a second the
      cursor is back on Windows. Plug it in again: the PCs reconnect.
- [ ] While controlling Ubuntu, stop sharing from GNOME's top bar: the cursor
      is back on Windows.

## How it works

- **Transport.** QUIC over UDP (`msquic`), always encrypted with TLS 1.3.
  `engine/net` only moves bytes and reports events; the decisions are in
  `engine/core`, which the tests run without a network.
- **Certificates.** Each PC presents its self-signed certificate and accepts
  exactly one: `peer_certificate`. Names and expiry dates do not matter, only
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
    Each carries the **total** movement since control started, so the next one
    makes up for a lost one, and late ones are ignored.
  - Clicks and scrolls repeat the totals, so they happen in the right place
    even if the motion before them was lost.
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
- Ubuntu receives movement amounts, not exact positions, so GNOME may apply its
  own pointer acceleration on top of Windows'. Exact positions (D30) need the
  monitor layout from issue #7.
