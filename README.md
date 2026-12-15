# EdgeCross

Share one keyboard and mouse across your Windows and Linux PCs: push the cursor
past the edge of one screen and it appears on the next machine.

> **Status:** early development (v0.0.1). A Windows PC's keyboard and mouse
> control an Ubuntu PC, switching at the screen edge or with a hotkey
> ([how to try it](docs/link.md)), once the two PCs are
> [paired with a 6-digit code](docs/pairing.md). The engine runs in the background
> with a [tray icon](docs/background-engine.md). See the
> [issues](https://github.com/aryan285patyal/EdgeCross/issues) for the plan and
> [docs/DESIGN.md](docs/DESIGN.md) for the design.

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

### Engine

Requirements: CMake 3.25+, [vcpkg](https://vcpkg.io) (`VCPKG_ROOT` set), and
MSVC (Visual Studio 2022+ C++ tools) on Windows or GCC 13+/Clang 17+ with Ninja
on Linux. On Linux also install the input injection libraries:
`sudo apt install pkg-config libei-dev libportal-dev` (the tests also need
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

The first time it opens, EdgeCross walks through the setup on each PC
([docs/first-run.md](docs/first-run.md)). To control an Ubuntu PC from a Windows PC, pair them
([docs/pairing.md](docs/pairing.md)), then see [docs/link.md](docs/link.md).
The dead corner, lock key, hotkeys and pointer speed are on the Settings screen
([docs/settings.md](docs/settings.md)).
EdgeCross never logs your keys and sends nothing anywhere: its short local log
and "Export diagnostics" are described in [docs/diagnostics.md](docs/diagnostics.md).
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

Avoid `--no-sandbox` outside of CI. The `.deb` package will set this up for you.

Engine + UI tests together (after building both):

```sh
cd ui
ENGINE_BIN=<path to edgecross-engine> npm run test:integration
npm run build && ENGINE_BIN=<path to edgecross-engine> npm run test:smoke
```

## Known limitations

- Only a Windows PC can control, and only an Ubuntu PC (GNOME on Wayland, logged
  in) can be controlled.
- PCs find each other only on the same network; over Tailscale or another
  subnet, pair by address ([docs/discovery.md](docs/discovery.md)).
- Ctrl+Alt+Del, the lock screen, UAC prompts and apps running as administrator
  stay on Windows. See [docs/windows-capture.md](docs/windows-capture.md#known-limitations).

## Privacy

EdgeCross never logs your key presses or clipboard contents, and has no
telemetry.

## License

[GPL-3.0](LICENSE)
