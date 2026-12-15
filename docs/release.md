# Releases

## What a release contains

| | Windows | Ubuntu |
| --- | --- | --- |
| Installer | `edgecross-<version>-x64.msi`, for the current user, no administrator rights | `edgecross-<version>-amd64.deb` |
| Installed to | `%LOCALAPPDATA%\Programs\EdgeCross` | `/opt/EdgeCross` |
| Shortcut | Start menu: EdgeCross | Applications: EdgeCross |

Both put the app (`edgecross-ui`) and the engine (`edgecross-engine`, with the
libraries from vcpkg it needs) in the same folder. Opening EdgeCross starts the
engine if it is not running, and the engine finds the app there when it opens
the settings or a problem. The last step of the [first-run
setup](first-run.md) turns on autostart, so the engine starts at every sign-in
afterwards. Settings live in the user's folder and stay when EdgeCross is
removed or updated.

The installers are not code signed. Windows SmartScreen therefore warns before
the first start ("More info", then "Run anyway"); the README says so.

## Making a release

1. Set the same version in `CMakeLists.txt` (`project(... VERSION x.y.z)`) and
   `ui/package.json`, and update `docs/release-notes.md`.
2. Merge that to `main`, then tag it and push the tag:

   ```sh
   git tag v0.1.0
   git push origin v0.1.0
   ```

3. The **Release** workflow checks that the tag matches both versions, builds
   and tests the engine on both systems, builds the `.msi` and the `.deb`, and
   attaches them to a **draft** GitHub Release with the release notes.
4. Run the hardware checklist below with the installers from the draft, then
   publish it.

To try the installers without a release, run the workflow by hand (Actions →
Release → Run workflow); the installers are then build artifacts.

To build one locally:

```sh
cmake --preset linux && cmake --build --preset linux        # or windows
cmake --install build/linux --config Release --prefix ui/engine-stage
cd ui && npm ci && npm run build
npx electron-builder --linux deb --publish never           # or: --win msi
```

The installer is in `ui/dist`. Its icon comes from `ui/build-resources`
(`icon.ico` for Windows, `icon.png` for Ubuntu); `python3 tools/make_icon.py`
draws both. The `.msi` cannot be built without the `.ico`.

## Hardware checklist

CI cannot press real keys on two real computers, so these are checked by hand
before publishing, with the installers from the draft release, one Windows PC
and one Ubuntu PC on the same network.

- [ ] Both installers install, and EdgeCross opens from the Start menu and the
      application list.
- [ ] Under 10 ms added latency on the LAN: `python tools/latency.py` on the
      Windows PC ([testing.md](testing.md#delay)).
- [ ] No stuck keys after switching mid-keypress: hold Shift, cross to Ubuntu,
      release it there; type on both; nothing repeats or stays held. The same
      the other way, and with a mouse button held at the edge.
- [ ] Switching works on every edge of the layout, including after moving a
      monitor on the Layout screen and after unplugging one.
- [ ] Pairing survives reboots: restart both PCs; they connect again without
      a new code.
- [ ] The engine autostarts on both machines after signing in, with the tray
      icon showing the connection.
- [ ] One hour of normal use without crashes: the engine and app still run,
      and `engine.log` shows no errors ([diagnostics.md](diagnostics.md)).
- [ ] Uninstalling removes the app and the engine; reinstalling keeps the
      pairing.

## Demo GIF

The README shows the pointer crossing from Windows to Ubuntu. Record both
screens side by side (a phone on a tripod works), crossing and typing on each
side, about 8 seconds, then convert it to a GIF of at most 5 MB, save it as
`docs/demo.gif` and replace the comment at the top of the README with
`![The pointer crossing from Windows to Ubuntu](docs/demo.gif)`.
