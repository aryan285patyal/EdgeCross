# EdgeCross

Share one keyboard and mouse between a Windows PC and an Ubuntu PC: push the
pointer past the edge of the Windows screen and it carries on on Ubuntu, with
the keyboard following it. Push it back and it returns.

<!-- A demo GIF of the pointer crossing from Windows to Ubuntu goes here (docs/release.md). -->

> **Status:** v0.1.0, the first release. Windows controls, Ubuntu is
> controlled, on the same local network. See the
> [issues](https://github.com/aryan285patyal/EdgeCross/issues) for the plan and
> [docs/DESIGN.md](docs/DESIGN.md) for the design.

## Install

Download both installers from the
[latest release](https://github.com/aryan285patyal/EdgeCross/releases/latest).

**Windows 10 or 11:** run `edgecross-0.1.0-x64.msi`. EdgeCross is not code
signed yet, so SmartScreen may say "Windows protected your PC". Choose
**More info**, then **Run anyway**. The installer only installs for you, so it
needs no administrator rights.

**Ubuntu 24.04 or later (GNOME on Wayland):**

```sh
sudo apt install ./edgecross-0.1.0-amd64.deb
```

Then open **EdgeCross** on both computers. The first time, it walks through
the setup ([docs/first-run.md](docs/first-run.md)): it explains the Windows
firewall prompt and Ubuntu's remote control dialog before they appear, pairs
the two computers with a 6-digit code, and opens the Layout screen, where you
place the monitors as they stand on your desk. The engine then starts whenever
you sign in.

## EdgeCross never logs your keys

Nothing on the input path writes to the log, so key codes, typed text and the
clipboard never reach it. The log records only events such as connections and
switches, stays on your computer, and is capped at 3 MiB. EdgeCross has no
telemetry and sends nothing anywhere but to your own paired computer, over an
encrypted connection. For a bug report, Settings → **Export diagnostics**
saves the log without the names of your computers or their addresses
([docs/diagnostics.md](docs/diagnostics.md)).

## Known limitations

- Only a Windows PC can control, and only an Ubuntu PC (GNOME on Wayland,
  signed in) can be controlled; one of each.
- No clipboard or file sharing yet.
- PCs find each other only on the same network; over Tailscale or another
  subnet, pair by address ([docs/discovery.md](docs/discovery.md)).
- Ctrl+Alt+Del, the lock screen, UAC prompts and apps running as administrator
  stay on Windows ([docs/windows-capture.md](docs/windows-capture.md#known-limitations)).
- The installers are not code signed, so Windows warns before the first start.

## Repository layout

```
engine/       C++20 background engine (CMake + vcpkg)
  core/       logic with no OS code: switching, layout, local API
  platform/   OS input capture/injection, monitors, tray, autostart; fake input for tests
  net/        QUIC transport, discovery, pairing
  ipc/        local API server for the UI (named pipe / Unix socket)
  app/        the edgecross-engine executable
ui/           React + TypeScript desktop UI in Electron
proto/        Protobuf messages between devices
tools/        Python test and measurement scripts
docs/         design and architecture notes
```

## Building

To make the installers, see [docs/release.md](docs/release.md).

### Engine

Requirements: CMake 3.25+, [vcpkg](https://vcpkg.io) (`VCPKG_ROOT` set), and
MSVC (Visual Studio 2022+ C++ tools) on Windows or GCC 13+/Clang 17+ with Ninja
on Linux. On Linux also install the input injection libraries:
`sudo apt install pkg-config libei-dev libglib2.0-dev` (the tests also need
`dbus-daemon`, which Ubuntu Desktop includes).

The first configure builds the dependencies, including OpenSSL for the encrypted
connection, and takes several minutes. On Windows keep `VCPKG_ROOT` short, such
as `C:\vcpkg`: OpenSSL's build fails when paths get too long.

```sh
cmake --preset windows        # or: cmake --preset linux
cmake --build --preset windows
ctest --preset windows
```

Run it: `build/windows/engine/app/Release/edgecross-engine.exe`
(Linux: `build/linux/engine/app/edgecross-engine`).

It runs in the background and shows a tray icon;
[docs/background-engine.md](docs/background-engine.md) explains that and how to
start it whenever you sign in.

To test two engines on one computer without hardware, or to measure the delay,
see [docs/testing.md](docs/testing.md).

To control an Ubuntu PC from a Windows PC with a build of your own, pair them
([docs/pairing.md](docs/pairing.md)), then see [docs/link.md](docs/link.md).
The dead corner, lock key, hotkeys and pointer speed are on the Settings screen
([docs/settings.md](docs/settings.md)).
When something goes wrong, both PCs say what and offer a fix: see
[docs/problems.md](docs/problems.md).
To check that EdgeCross can control an Ubuntu desktop, see
[docs/linux-injection.md](docs/linux-injection.md). To try keyboard and mouse
capture on Windows, see [docs/windows-capture.md](docs/windows-capture.md).

### UI

Requirements: Node.js 24+.

```sh
cd ui
npm install
npm run dev          # start the app with hot reload
npm test             # unit tests
npm run typecheck
```

With the engine running, the window shows **Engine connected** and the engine
version; without it, **Engine not running**.

[ui/README.md](ui/README.md) explains the design and the shared components.

**Ubuntu 24.04+ (development only):** Ubuntu restricts the user namespaces
Electron's sandbox uses, so the Electron binary in `node_modules` may refuse to
start. Give its sandbox helper the permissions it expects (once per
`npm install`):

```sh
sudo chown root:root node_modules/electron/dist/chrome-sandbox
sudo chmod 4755 node_modules/electron/dist/chrome-sandbox
```

Avoid `--no-sandbox` outside of CI. The `.deb` package sets this up by itself.

Engine + UI tests together (after building both):

```sh
cd ui
ENGINE_BIN=<path to edgecross-engine> npm run test:integration
npm run build && ENGINE_BIN=<path to edgecross-engine> npm run test:smoke
```

## License

[GPL-3.0](LICENSE)
