# Pairing

Two PCs share the keyboard and mouse only after they were paired once (D5).
One PC shows a 6-digit code, and the code is entered on the other one. From
then on each PC trusts exactly the other's certificate, also after restarts,
and refuses every other device.

## Pairing two PCs

You need the engine running on both PCs ([background-engine.md](background-engine.md)).

1. On one PC, open EdgeCross, choose **Pairing**, then **Show a code**. It
   shows the code and the addresses of the PC.
2. On the other PC, choose **Pairing**, and under **Enter a code** type one of
   those addresses and the code, then **Pair**.
3. Both say *Paired with …* within a second. The PCs connect by themselves now,
   and the Devices screen lists the other PC.

Either PC can show the code. The Windows PC connects to Ubuntu, so it needs
Ubuntu's address: it remembers the address it typed, or the address Ubuntu
came from. Discovery finds PCs on the same network by itself, fills in their
address, and follows Ubuntu when its local address changes
([discovery.md](discovery.md)).

If Ubuntu's firewall is on, allow the port: `sudo ufw allow 24850/udp`. Pairing
uses the same port as the link.

A code is shown for 10 minutes. After a wrong code, or an attempt that broke
off or took longer than 30 seconds, the PC shows a **new** code (see below for
why).

### Removing a paired PC

The Devices screen has **Remove** for each paired PC. If the PCs are connected
at that moment, the other one removes this PC too. If not, the other one finds
out when it next tries to connect: it is refused and says *… does not accept
this PC*, with **Pair again**. Remove the PC there as well, then pair again.

## Files

In the settings folder (`%APPDATA%\EdgeCross` or `~/.config/edgecross`):

| File | What it is |
|------|------------|
| `device.key` | This PC's private key, made on the first start. Only you can read it; it never leaves the PC |
| `device.crt` | Its self-signed certificate, which paired PCs pin |
| `paired.json` | The paired PCs: name, certificate and, for the PC that connects, the address |
| `link.json` | Optional settings, see below |
| `local-api.key` | Lets the settings app check that it talks to your engine ([ipc.md](ipc.md)) |

Deleting `device.key` or `device.crt` makes a new identity at the next start;
every paired PC must then be paired again.

`link.json` may hold `device_name` (the name other PCs see; the host name by
default), `listen` (the UDP port, 24850 by default), and on Windows the
`layout` and `hotkeys` from [link.md](link.md#5-describe-the-monitor-layout).
Restart the engine after changing it. Pairing replaced its `connect`,
`certificate`, `private_key` and `peer_certificate`: the engine refuses a file
that still has them, and says so.

## How it works

- **Identity.** Each engine makes an EC P-256 key and a self-signed certificate
  (valid for 100 years) with OpenSSL. Names and dates in it do not matter:
  devices compare whole certificates.
- **Its own connection.** Pairing is a QUIC connection with its own protocol
  name (ALPN `edgecross-pair`) on the link's port. It accepts any certificate,
  because the exchange below checks it; the link (`edgecross`) accepts only
  paired ones. Messages are `PairMessage` in
  [peer.proto](../proto/edgecross/v1/peer.proto).
- **The code never travels.** Both PCs prove that they know the same code and
  that each sees the other's real certificate. The code has 20 bits, and they
  settle one bit per round, like Bluetooth's *passkey entry*:
  1. The PC that entered the code sends a commitment: HMAC-SHA-256 with a new
     random nonce as key, over the bit, the round, and the SHA-256 of both
     certificates as it sees them.
  2. The PC that shows the code answers with its own commitment.
  3. The first one reveals its nonce; the other checks the commitment against
     its own bit and certificates, and only then reveals its nonce.
  4. The first one checks that. After 20 rounds both send `PairDone` and store
     the other's certificate.
- **Why it is safe.** A device in between presents its own certificate to
  each PC, so the certificates in the commitments differ and the first check
  fails, even with the right code. To learn a bit it must first commit to it,
  so it has to guess each bit before it learns it: it succeeds with a chance of
  1 in 2^20 (about one in a million) per code. That is why a code is never used
  again after a failed or slow attempt.
- **Unpairing.** Removing the connected PC closes the link with the reason
  `unpaired` (QUIC application error 8), and the other PC removes this one when
  it receives it. A PC whose certificate is refused learns it from TLS and
  shows the `not-paired` problem ([problems.md](problems.md)).

## What to check

- [ ] Pair with the code shown on Ubuntu and entered on Windows, and the other
      way round. Both PCs list each other.
- [ ] A wrong code pairs neither PC, and the showing PC shows a new code.
- [ ] Restart both PCs: they connect without pairing again.
- [ ] A third device, or a PC whose `device.key` was deleted, cannot connect.
- [ ] Remove the PC on either side while connected: both lists are empty.
- [ ] Remove it on one side while the other is off: when it comes back, it says
      *… does not accept this PC*.
