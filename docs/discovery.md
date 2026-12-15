# Discovery

PCs with EdgeCross find each other on the local network by themselves (D15).
Finding a PC only lists it: sharing the keyboard and mouse still needs pairing
([pairing.md](pairing.md)), and an unpaired PC can never connect.

## Using it

The **Devices** screen has three parts:

- **Paired computers**, each with *Connected* and the round trip to it
  (*Connected · 2.3 ms*), or *Not connected*.
- **On this network**: PCs with EdgeCross that are not paired yet. **Pair**
  opens the Pairing screen with that PC's address filled in. On the other PC,
  choose **Pairing**, then **Show a code**, and type that code here.
- **Add by address**, for a PC that discovery cannot see, such as one reached
  over Tailscale or ZeroTier, or on another subnet. Type its IP address or name
  on the Pairing screen.

The Pairing screen also offers the PCs it found as buttons under the address
field.

A PC shows up within a few seconds of starting EdgeCross. One that stops
cleanly disappears at once; one that loses power or its network disappears
within 2 minutes.

### Windows Firewall

Discovery receives messages from the network, so the first time it runs,
Windows asks whether `edgecross-engine` may use networks. Choose **Allow** for
private networks. So that this question never comes out of nowhere at login,
the engine on Windows starts discovery only once the settings app shows the
Devices or Pairing screen, which explains it. After that first time
(remembered in `discovery-started` in the settings folder), it starts with the
engine.

If you chose **Cancel**, discovery finds nothing, but pairing and sharing by
address still work. To fix it, open *Windows Security → Firewall & network
protection → Allow an app through firewall* and tick `edgecross-engine` for
*Private*.

On Ubuntu, nothing asks. If `ufw` is on, allow mDNS:
`sudo ufw allow 5353/udp`.

### Addresses that change

The Windows PC connects to the address it paired with. If discovery hears a
paired PC at another address in the local network (10.x, 172.16–31.x,
192.168.x, 169.254.x), the Windows PC uses the new address from then on, and
pairing again is not needed. An address that was typed as a name, or that is
outside these networks (such as Tailscale's 100.x), is kept as it was, because
it was chosen on purpose.

## How it works

Discovery uses multicast DNS (RFC 6762) with DNS service discovery
(RFC 6763), the same as printers and AirPlay, on UDP port 5353 and the group
224.0.0.251. EdgeCross shares the port with Avahi or Windows' own mDNS.
`avahi-browse _edgecross._udp` lists EdgeCross PCs (resolving them with `-r` finds no host address, see below).

Each engine announces the service `_edgecross._udp.local` with the instance
*Name (id)*:

| Record | Holds |
|--------|-------|
| PTR | `_edgecross._udp.local` → the instance |
| SRV | the UDP port where it accepts pairing and links (24850 by default) |
| TXT | `id` (the start of the SHA-256 of its certificate, as in `devices.list`), `name`, `v` (the link protocol version), `app` (the EdgeCross version) |

There is no A record: the address a PC is listed with is the one its
announcement came from.

- At the start, an engine announces itself twice, a second apart, and asks
  who is there. It asks again after 1, 2, 4, 8, 16 and then every 30 seconds,
  and after 5 seconds when someone looks at the list.
- It answers every question, at most once a second.
- Announcements live for 120 seconds. Stopping announces a lifetime of 0
  ("goodbye").
- Only IPv4, on every interface that is up and can multicast.

Nothing in an announcement is secret, and nothing in it is trusted: the `id`
only matches a PC with a paired device, and the link checks the certificate
itself.

## Latency

While two PCs are connected, each sends a `Ping` datagram every second; the
other answers with a `Pong` carrying the same number. The round trip is
smoothed like TCP's (7/8 old, 1/8 new) and shown on the Devices screen.
Versions without `Ping` skip it and never answer; then no latency is shown.

## Manual checklist

- [ ] Start EdgeCross on both PCs on the same network: each lists the other
      under **On this network** within 5 seconds.
- [ ] **Pair** on Windows, **Show a code** on Ubuntu, type the code: the PCs
      pair, and Ubuntu moves to **Paired computers**.
- [ ] Connected: the Devices screen shows *Connected · … ms*, under 10 ms on a
      LAN.
- [ ] Windows on a fresh user: the firewall question appears only when the
      Devices screen is open, not at login.
- [ ] Change Ubuntu's IP address (for example, another DHCP lease): Windows
      connects again within a minute, without pairing again.
- [ ] Stop the engine on Ubuntu: it disappears from Windows' list at once.
- [ ] Over Tailscale: **Add by address** with the Tailscale IP pairs, and the
      address stays after the PCs meet on the LAN.
