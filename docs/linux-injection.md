# Input injection on Ubuntu (GNOME, Wayland)

Wayland does not let ordinary apps fake input, so EdgeCross asks GNOME for it
through the **XDG RemoteDesktop portal** and then sends events with **libei**
(design decision D2). The same portal session also gives EdgeCross the
clipboard (D10). This page explains how that works, how to test it on a real
Ubuntu PC, and what the spike found (issue #4).

## How it works

1. The engine calls the portal (`org.freedesktop.portal.Desktop`) over D-Bus
   with GDBus, on a D-Bus connection of its own. It no longer uses libportal,
   which has no clipboard and does not show the session handle the clipboard
   needs. The calls are:
   1. `RemoteDesktop.CreateSession`.
   2. `RemoteDesktop.SelectDevices` for a keyboard and a pointer, with
      `persist_mode` 2 (until the user revokes it) and the restore token saved
      by the last run.
   3. `ScreenCast.SelectSources`, only with `--monitors` (see below).
   4. `Clipboard.RequestClipboard`, which the portal accepts only before
      `Start`. A portal without a clipboard still gives remote control.
   5. `RemoteDesktop.Start`.

   Calls that may need the user answer later with the `Response` signal of a
   Request object, whose path the engine knows in advance from its
   `handle_token`. If the session ends, the portal sends `Session.Closed`;
   when the engine stops, it calls `Session.Close`.
2. GNOME shows its remote control dialog at `Start`, unless the restore token is
   still valid. If the user declines, the engine stops with exit code 3.
3. The portal returns a **new** restore token on every start, and the old one
   stops working. The engine saves the new one each time to
   `$XDG_STATE_HOME/edgecross/remote-desktop.token`, falling back to
   `~/.local/state/edgecross/remote-desktop.token`. The file is mode 0600 in a
   0700 folder, because anyone with the token can skip the dialog.
4. `RemoteDesktop.ConnectToEIS` hands over an EIS socket. libei, running as a
   *sender*, binds the seat's pointer, absolute pointer, button, scroll and
   keyboard capabilities. It then waits for GNOME to add and resume the devices.
5. Each event is followed by a frame, which makes GNOME apply it:
   - Keys are sent as Linux evdev codes, converted from the HID usage codes
     EdgeCross uses on the wire (D9).
   - Scrolling is sent as continuous scrolling, 10 units per wheel click. GNOME
     rounds libei's discrete scrolling down to whole clicks, which would lose
     the small steps of touchpads and high-resolution wheels.
   - Pointer moves use absolute coordinates when GNOME offers an absolute
     pointer. These are GNOME's logical pixels, across all monitors. Otherwise
     the pointer is pushed into the top-left corner and then moved relatively,
     which is exact only without pointer acceleration.
6. If the user stops sharing from GNOME's top bar, or the session ends, libei
   reports a disconnect (or removes the seat), or the portal session sends
   `Closed`. The engine then stops with exit code 4 instead of crashing.

Each failure is a typed `InjectionError` (portal unavailable, permission
denied, session closed, no devices). For now `--inject-test` turns it into a
message and an exit code. When the engine starts injecting for real, the same
error becomes the engine status that the UI shows as a popup (D17).

## The clipboard

A program without a window cannot use the clipboard on Wayland, so EdgeCross
uses the clipboard of the RemoteDesktop session
(`org.freedesktop.portal.Clipboard`). `Start` says whether the portal enabled
it (`clipboard_enabled`); if not, `PortalInjector::clipboard()` is empty and
only the clipboard is missing. The portal's signals are handled on the thread
that runs the link, together with libei's events.

- **Changes:** the portal sends `SelectionOwnerChanged` whenever the clipboard
  gets a new owner, with its MIME types. Changes made by another program count;
  the ones EdgeCross makes itself (`session_is_owner`) do not.
- **Reading** uses `SelectionRead`, which returns a pipe to read the data from.
  Only text and PNG images are read. Text is taken from
  `text/plain;charset=utf-8`, else `UTF8_STRING`, else `text/plain`.
  Content that a password manager marks with `x-kde-passwordManagerHint` set
  to `secret` (or with a hint that cannot be read) is not read at all.
  Reading stops at 10 MB (the content is then too big to share), and after
  about a second, so that a program that does not deliver cannot hold up the
  keyboard and mouse.
- **Writing** calls `SetSelection` with the MIME types EdgeCross has: text
  under `text/plain;charset=utf-8`, `text/plain`, `UTF8_STRING`, `STRING`
  and `TEXT`, and images under `image/png`. EdgeCross keeps the data. When
  someone pastes, the portal sends `SelectionTransfer`; EdgeCross answers with
  `SelectionWrite` (a pipe to write the data to) and `SelectionWriteDone`.

The monitors' names, places and sizes come from GNOME's
`org.gnome.Mutter.DisplayConfig` D-Bus service, which needs no permission.

The code is in `engine/platform/linux/` (portal session and clipboard, libei and
monitors) and `engine/core/` (the OS-free key mapping and test script).

## Running the test

You need a real Ubuntu desktop logged in to **GNOME on Wayland**. WSL and
headless machines have no RemoteDesktop portal.

```sh
sudo apt install build-essential cmake ninja-build pkg-config libei-dev libglib2.0-dev
# plus vcpkg with VCPKG_ROOT set, as in the README
cmake --preset linux && cmake --build --preset linux
ctest --preset linux
```

Open an empty text editor window (for example GNOME Text Editor), then run this
from a terminal:

```sh
build/linux/engine/app/edgecross-engine --inject-test
```

The test:

1. prints the GNOME Shell version, the portal version and where the token is
   kept;
2. asks GNOME for remote control (choose **Share** in the dialog);
3. prints the input devices GNOME created, with their capabilities and screen
   regions;
4. counts down 5 seconds. Click into the text editor now;
5. moves the pointer to the centre of the first screen and clicks, scrolls
   3 clicks down and back up, then types `Hello from EdgeCross! 123 @#$ ()`.

Options: `--x <px> --y <px>` set the click position, `--text <text>` sets what
to type (US layout, printable ASCII), `--delay <s>` sets the countdown, and
`--hold <s>` keeps the session open afterwards, and `--monitors` also shares
the monitors (see the absolute pointer check below). Run
`edgecross-engine --inject-test --help` for details.

| Exit code | Meaning |
|-----------|---------|
| 0 | Test finished |
| 3 | The dialog was declined, or not answered within 2 minutes |
| 4 | Remote control was stopped while the test ran |
| 5 | No portal, no EIS connection, or no input devices |
| 64 | Bad options |

### Checklist for issue #4

Run each step and note the result in the findings table below.

1. **First run:** GNOME shows the dialog. After **Share**, the text appears in
   the editor and the token file exists:
   `ls -l ~/.local/state/edgecross/` shows `-rw-------`.
2. **Second run:** run the same command again. No dialog appears, and the output
   says `Saved token offered: yes`.
3. **After a reboot:** log in and run it again. Still no dialog.
4. **Deny:** delete the token file
   (`rm ~/.local/state/edgecross/remote-desktop.token`), run the command, and
   choose **Cancel**. The output explains the problem and the exit code is 3
   (`echo $?`).
5. **Revoke while running:** run with `--hold 60`. When the test has finished
   typing, stop remote control from the indicator in GNOME's top bar. The output
   explains the problem and the exit code is 4.
6. **Exact position:** run with `--x 10 --y 10`. The pointer lands in the
   top-left corner. Note whether the output says `Absolute pointer: yes`.
7. **Absolute pointer with monitors shared:** if step 6 said `no`, run again
   with `--monitors` and choose your monitors in the dialog. Note whether the
   output now says `Absolute pointer: yes` and lists one region per monitor.
   GNOME may offer screen regions only when a screen cast is part of the
   session; this step finds out. A run with `--monitors` saves a different
   kind of token, so the next run without it shows the dialog again.

## Findings

Build and API facts, checked on Ubuntu 26.04 (WSL):

- Ubuntu 26.04 ships **libei 1.5.0** and GLib 2.88. The portal is called with
  GLib's GDBus, so libportal is not needed.
- The engine builds without warnings with GCC 15, and all unit tests pass
  (key mapping, token file, and the portal session and clipboard against a
  fake portal on a private D-Bus).
- With no portal available, `--inject-test` exits with code 5 and a clear
  message, and does not create the token folder.

Behaviour of GNOME's compositor, checked with mutter 50.1 running headless with
two virtual monitors. The portal and its dialog were replaced by a small stand-in
that asks mutter for the session directly, so the dialog and the token are *not*
covered:

- GNOME creates an absolute pointer **without** a screen cast, so `--monitors`
  is not needed. It covers all monitors in logical pixels, also with one of them
  rotated and scaled to 125%.
- Positions are exact: a window received the coordinates that were sent.
- A quarter of a wheel click arrives as 30/120 of a click, and a full click as
  120/120.
- `DisplayConfig.GetResources` leaves out virtual monitors, so the monitors are
  read with `GetCurrentState`, and only the physical sizes with `GetResources`.

The rest must be checked on a real GNOME session. Results so far:

| Check | Result |
|-------|--------|
| Ubuntu / GNOME Shell / portal version | *not yet run* |
| Dialog on first run | *not yet run* |
| No dialog on second run (restore token) | *not yet run* |
| No dialog after reboot | *not yet run* |
| Clear error after declining (exit 3) | *not yet run* |
| Clear error after stopping from the top bar (exit 4) | *not yet run* |
| Devices and capabilities GNOME creates | *not yet run* |
| Absolute pointer available? Regions match the monitors? | *not yet run* |
| Absolute pointer with `--monitors`? | *not yet run* |
| Keys typed correctly (US layout) | *not yet run* |
| Scroll direction correct | *not yet run* |
| Clipboard: text and a PNG image copied both ways | *not yet run* |
| Password from KeePassXC not shared | *not yet run* |

To fill in a row, paste the relevant part of the `--inject-test` output into
issue #4 and update this table.
