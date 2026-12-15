The first release of EdgeCross: the keyboard and mouse of a Windows PC control
an Ubuntu PC over the local network, switching at the edge of the screen.

## What is in it

- Edge switching with dead corners, a lock key and jump hotkeys; the keyboard
  follows the pointer, and no key stays held after a switch.
- Pairing with a 6-digit code, and an encrypted connection (QUIC with pinned
  certificates) between the paired computers only.
- Computers find each other on the local network; pairing by address works
  across subnets and Tailscale.
- A Layout screen to place the monitors of both computers as they stand on the
  desk, shared between them, and kept up to date when monitors change.
- Settings for the dead corner, lock key, hotkeys, pointer speed per computer
  and autostart, applied at once.
- A first-run setup, notifications that say what went wrong with a fix, a
  local log that never records keys, and "Export diagnostics".

## Install

- **Windows 10/11:** run the `.msi`. It is not code signed, so SmartScreen
  warns: choose More info, then Run anyway.
- **Ubuntu 24.04+ (GNOME on Wayland):** `sudo apt install ./edgecross-*.deb`

Then open EdgeCross on both computers and follow the setup.

## Known limitations

Windows controls and Ubuntu is controlled, one of each. No clipboard or file
sharing yet. Ctrl+Alt+Del, UAC prompts and apps running as administrator stay
on Windows.
