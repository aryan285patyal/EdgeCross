# Testing two engines without hardware

The engine can run with **fake input**: no real keyboard, mouse or desktop, and
no permission dialog. Two such engines on one computer form a complete link,
with the real switching logic, encryption and network code in between, so it can
be tested automatically on Windows and Ubuntu (issue #8, design decision D31).

## The tests

Build the engine first ([README](../README.md#building)). The scripts need
Python 3.10 or later and nothing else.

```sh
python tools/end_to_end_test.py     # on Ubuntu: python3
```

It checks that input arrives in order and in the right place, that nothing stays
held (also with random input and when either engine crashes), and that the
engines reconnect. CI runs it on both systems for every pull request.

```sh
python tools/background_engine_test.py
```

This one checks the engine as it runs after the login: in the background, only
once, and independent of the settings app
([background-engine.md](background-engine.md)). On Ubuntu it also starts two engines that
must find each other on the network and see each other leave
([discovery.md](discovery.md)); that needs multicast, which most networks and
containers allow.

`ENGINE_BIN` names the engine to test, if it is not this checkout's build.

Windows may ask whether the engine may use the network, because the listening
one waits for a connection. The tests work either way: they stay on this
computer.

## Delay

```sh
python tools/latency.py
```

This measures the engines' own share: the time from the moment an event is
captured on one engine until it comes out of the other. The target for the MVP
is **under 10 ms on a LAN** (D20); the script fails if more than 5% of the events
take longer or get lost, judging mouse movement and keys separately (`--target`
changes the limit).

To include your network, run this on the other PC (on Ubuntu, with its firewall
on, first `sudo ufw allow 24851/udp`):

```sh
python3 tools/latency.py --echo
```

and then this one, with the other PC's address:

```sh
python tools/latency.py --peer 192.168.1.20
```

It adds the time one way to that PC, taken as half of a round trip.

Two parts of the real way are missing, because fake input skips them: the
Windows hook, whose time `--capture-test` prints
([windows-capture.md](windows-capture.md)), and handing the input to GNOME
through libei, which nothing measures yet.

## Fake input by hand

Add `--fake-input` to a [link file](link.md#without-pairing-link-files) command:

```sh
edgecross-engine --link link.json --fake-input
```

Each fake PC has one monitor, `FAKE-1`: 1920 x 1080 pixels, 508 x 286 mm. Either
system can take either side.

The PC that **connects** has the fake keyboard and mouse. It performs the lines it
reads from its standard input:

| Line | Meaning |
|------|---------|
| `key <usage> down` or `up` | A key, as a decimal USB HID usage: `key 4 down` presses A |
| `button <name> down` or `up` | `left`, `right`, `middle`, `back` or `forward` |
| `move_by <dx> <dy>` | Mouse movement in pixels. The cursor starts in the middle of the screen |
| `scroll <dx> <dy>` | Wheel movement in 1/120ths of a click |
| `copy <text>` | Copies the text (both PCs read this one) |
| `copy_large <bytes>` | Copies that many bytes of text (both PCs) |

Both print what happens as `fake <microseconds> <what>`. All programs on one
computer use the same clock for this, so the times of two engines can be
compared.

| What | Printed by |
|------|------------|
| `captured <event>` | the connecting PC, for every line it performed |
| `local <event>` | the connecting PC, if its own programs see the event |
| `ready` | the connecting PC, when the other one is connected and switching works |
| `control remote`, `control local` | the connecting PC, when control switches |
| `error <text>` | the connecting PC, for a line it does not understand |
| `<event>` | the listening PC, for every event it receives. Exact positions are `move_to <x> <y>` |
| `clipboard <text>` | either PC, when the other one's clipboard arrives; over 100 bytes as `<n> bytes` |

Both engines stop when their standard input ends. Events still under way at that
moment may not arrive, so wait for the last one first.

A listening engine with fake input prints **every key it receives**, and both
print **what arrives on the clipboard**. Never connect one to a PC on which you
type or copy anything private.
