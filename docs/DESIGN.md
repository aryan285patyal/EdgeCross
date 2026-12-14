# EdgeCross — Design Doc

> Status: **design finalised** (4 grilling rounds, 2026-12-10).
> Share one keyboard and mouse across PCs by pushing the cursor past a screen edge. Clipboard, files, internet mode and phones come later.

## 1. Goals

- **Why:** learning project **and** an open-source app shipped on my portfolio. The core is built from scratch. Existing projects (Lan Mouse, Deskflow, Input Leap) are reading material. Lan Mouse code (GPL-3.0) may be reused with credit; check Deskflow's GPL-2.0-based license before copying from it.
- **Starting setup:** Windows 11 PC (has the only keyboard + mouse) and Ubuntu 26.04.1 LTS PC (GNOME, **Wayland only**).
- **Approach:** build the most proven, simplest path first; port to other OS versions later.

## 2. Product decisions

| # | Topic | Decision |
|---|-------|----------|
| D1 | Purpose | Learning + open-source portfolio app with real releases. |
| D2 | Linux target | Ubuntu 26.04 Wayland (GNOME). Input injection through the **XDG RemoteDesktop portal + libei**. The portal's restore token is saved so the permission prompt appears only once. Other distros / X11 later. Spike results: [linux-injection.md](linux-injection.md). |
| D3 | Roles | **Equal peers** in the protocol: any device can send or receive input. The MVP builds only *Windows sends → Ubuntu receives*, but every engine contains both capture and inject code paths. |
| D4 | Phones | Far future, scoped after the MVP. Leading idea: phones join clipboard and file sharing. Phones receiving keyboard and mouse would need a Bluetooth keyboard/mouse emulator (BlueZ on Linux or an ESP32 dongle), not a phone app. iOS can only read the clipboard while the app is open on screen. |
| D5 | Security | Encrypted from day one. One-time **pairing** with a 6-digit code or QR code; each device pins the other's certificate. No unpaired device can connect. |
| D6 | Internet mode | First version: run over **Tailscale/ZeroTier**; the app just sees IP addresses. |
| D7 | Edge switching | Switch instantly at a shared edge. Dead corners (~20 px) on by default. **Scroll Lock** keeps the cursor on the current screen. Optional hotkeys jump to a specific machine. Edges do not switch while a mouse button is held. Details: [link.md](link.md#how-it-works). |
| D8 | Layout model | **Free canvas of monitors**: every machine reports its real monitors, and the user drags each monitor on one shared canvas. Edges connect only where monitors touch. Crossing uses **physical alignment** (no proportional rescaling). |
| D9 | Keys | Send **physical keys**; the receiving machine's keyboard layout produces the character. Known limits: Ctrl+Alt+Del can't be captured, and capture stops on the Windows lock screen and UAC prompts. A **Windows system service** fixes this in a later version. Capture details: [windows-capture.md](windows-capture.md). |
| D10 | Clipboard | Text and images first, synced **when the cursor switches** machines, 10 MB cap, skip anything password managers mark as sensitive. Files over the clipboard come later. |
| D11 | File transfer | v1: drag a file across the edge and it lands in a fixed folder (e.g. `~/Downloads/EdgeCross`) with a progress popup, plus a "Send to…" option in the right-click menu or tray. v2: the file lands in the folder where it was dropped. v3: drop into apps. |
| D13 | Process structure | A **background engine** (no window, starts at login, tray icon with status, lock toggle and "Open settings") plus a **separate UI app** that talks to it locally and can be closed anytime. |
| D15 | Discovery | mDNS auto-discovery on LAN, plus manual IP/hostname entry (needed for Tailscale). Discovery only lists devices; connecting requires pairing. |
| D16 | Mouse feel | The sending machine applies its own acceleration and sends the result, so speed feels the same on every screen. Per-machine speed multiplier in settings. |
| D17 | MVP limits + failure UX | Accepted for the MVP: Ubuntu must be logged in; one-time Ubuntu permission prompt; recovery when Ubuntu's session or portal ends; elevated Windows apps may block capture. **On any such problem, both devices show a small popup naming the problem and the next step to fix it.** If the connection drops, the cursor always snaps back to the machine with the physical mouse. Limits are listed in the README. |
| D18 | UI | One custom, consistent design on all OSes, with dark and light themes. MVP screens: Devices, Layout (the showpiece, gets the most polish), Pairing, Settings, Tray menu, First-run setup. |
| D19 | Name, license, release | Name **EdgeCross** (renamed from "crossover" to avoid the CodeWeavers CrossOver trademark). License **GPL-3.0**. Releases on GitHub: Windows `.msi` + Ubuntu `.deb`, built by GitHub Actions, no paid code signing (the SmartScreen warning is documented). Windows + Linux now; **macOS later**. |
| D21 | Layout ownership | One shared layout, replicated to every paired device and editable from any device's UI. Concurrent edits: newest wins. |
| D22 | Group size | Designed for up to **8 devices**, each connected directly to all others (full mesh). The MVP tests 2. |
| D23 | Monitor changes | Auto-adjust: other monitors stay put, the missing one is removed, and a popup explains which edges changed. Each monitor's position is remembered and restored when it reconnects. |
| D24 | Popups | Native OS notification to get attention; clicking it opens a small custom window with details and a "Fix it" button. |
| D25 | Easy internet mode (future) | Embed Tailscale via **`libtailscale`**: an "Enable internet mode" button plus a one-time browser sign-in; no separate Tailscale install. |
| D26 | Logs and privacy | Rotating local logs, an **"Export diagnostics"** button, **no telemetry**. Logs **never** record key presses or clipboard contents, only events like "key event sent". The one exception is `--fake-input`, a test mode that prints the input it receives ([testing.md](testing.md)). |

## 3. Technical decisions

| # | Topic | Decision |
|---|-------|----------|
| D12 | Stack | **C++20 engine** (CMake + vcpkg; libei + portals on Linux, Win32 hooks / Raw Input on Windows, `msquic` for QUIC) and a **React + TypeScript UI in Electron**. Python only for test scripts and tooling, never the engine (hook timeouts, immature libei bindings, antivirus false positives). The Electron shell could be swapped for Tauri later without touching the engine or React code. |
| D14 | Transport | **QUIC**: unreliable datagrams for pointer motion, reliable streams for keys, control messages, clipboard and files. Self-signed certificate per device, pinned during pairing. The network layer can run over `libtailscale` later (D25). |
| D27 | Repo layout | Monorepo (below). **`engine/core` never touches OS code**, so the hard logic is testable anywhere and macOS is one new `platform/macos` folder. |
| D28 | Engine ↔ UI | Local **named pipe** (Windows) / **Unix socket** (Linux) carrying newline-delimited **JSON-RPC 2.0**. Nothing is exposed on the network. The OS-free protocol logic lives in `engine/core` (testable anywhere); the transports live in `engine/ipc`. Details: [ipc.md](ipc.md). |
| D29 | Wire format | **Protobuf** for every message between devices. Devices exchange a protocol version when they connect; incompatible versions are refused with a popup ("Update EdgeCross on Ubuntu"). |
| D30 | Cursor authority | **The sending device tracks a virtual cursor** across the whole layout, decides edge crossings itself, and tells the receiver the exact position. Falls back to sending movement amounts on platforms that can't place the cursor at an exact position. |
| D31 | Testing | GoogleTest unit tests for `core`; a fake-input mode running two engines on one machine ([testing.md](testing.md)); CI on Windows and Ubuntu for every pull request; a latency script in `/tools`; a manual hardware checklist (D20) before each release. |
| D20 | MVP done when | Under 10 ms added latency on LAN; no stuck keys after switching mid-keypress; switching works on every layout edge; pairing survives reboots; engine autostarts on both machines; one hour of normal use without crashes. |

### Repo layout

```
/engine        C++20, CMake + vcpkg
  /core          layout geometry, switching state machine, sessions, and the OS-free
                 half of the local API (JSON-RPC dispatch, per-connection session) (no OS code)
  /platform      windows/ and linux/: capture, inject, monitors, clipboard (shared interfaces);
                 fake/: simulated input for tests
  /net           QUIC transport, mDNS discovery, pairing
  /ipc           local API transport for the UI (named pipe / Unix socket servers)
  /app           the edgecross-engine executable (argument parsing, signal handling)
/ui            React + Electron (TypeScript)
/proto         Protobuf definitions for device-to-device messages (the UI's local API is JSON-RPC)
/tools         Python test and latency scripts
/docs          DESIGN.md, known limitations, architecture notes
```

### Initial message set

`Hello/Version`, `Pair*`, `MonitorInfo`, `LayoutUpdate`, `Enter(edge, position)`, `Leave`, `PointerMotion`, `PointerButton`, `Scroll` (smooth / high-resolution), `Key(physical code, down/up)`, `ReleaseAllKeys`, `ClipboardOffer/Data`, `FileOffer/Chunk/Done`, `Ping`.

## 4. MVP milestones

The riskiest parts come first, so a dead end shows up early.

| # | Milestone | Done when |
|---|-----------|-----------|
| M0 | Skeleton | Repo, CMake/vcpkg, Electron app opens, CI builds on Windows and Ubuntu. |
| M1 | Windows capture | Mouse and keyboard events are logged; the Windows cursor can be hidden and held while "remote". |
| M2 | Ubuntu inject | Portal permission + libei work; a test script moves the cursor and types on Ubuntu. **Biggest risk.** |
| M3 | Wire them together | QUIC between two engines with a hard-coded key; Windows input drives Ubuntu. |
| M4 | Edge switching | Hard-coded layout, virtual cursor, enter/leave, release all keys, snap back when the connection drops. |
| M5 | Pairing + discovery | mDNS, 6-digit code, pinned certificates, survives reboot. |
| M6 | UI | Devices + Layout canvas + Settings screens, connected to the engine. |
| M7 | Polish | Tray, autostart, popups with "Fix it", first-run setup. |
| M8 | Release v0.1 | `.msi` + `.deb` via GitHub Actions, README, known limitations, demo GIF. |

## 5. Roadmap after the MVP

1. Clipboard (text + images).
2. File transfer v1 (fixed folder + "Send to…").
3. Ubuntu as sender too (full peer support).
4. Internet mode via Tailscale (manual setup), then the built-in `libtailscale` setup.
5. Windows system service (lock screen, UAC, Ctrl+Alt+Del).
6. File transfer v2 / v3 (drop where you release, drop into apps).
7. Phones (scope TBD).
8. macOS; other Linux versions / X11.

## 6. Open questions

None. All design branches have been decided.
