# The shared clipboard

Copy on one PC, move the pointer to the other one, and paste there (issue #37,
design decision D10). The clipboard moves with the pointer: when the pointer
leaves a PC, by an edge or a hotkey, the PC it goes to gets what was last
copied on the PC it left.

## What is shared

- **Text** (UTF-8) and **pictures** (PNG). A copy that has both, such as a
  selection in a browser, keeps both. Everything else (files, rich text, other
  formats) stays on the PC where it was copied.
- Only what changed since the last switch is sent, so moving back and forth
  costs nothing.
- **Up to 10 MB.** A larger copy is not sent, and a notification says so once
  for that copy. The other PC keeps its own clipboard.
- **Passwords stay.** A copy that a password manager marks as secret is never
  sent: on Windows the formats `ExcludeClipboardContentFromMonitorProcessing`
  and `CanIncludeInClipboardHistory` (with 0), on Ubuntu
  `x-kde-passwordManagerHint` (with `secret`).
- **Nothing is logged.** Logs and diagnostics never contain what was copied
  (D26).

Settings → Clipboard turns sharing off ([settings.md](settings.md#clipboard)).
A PC with sharing off sends nothing and ignores what the other one sends.

## How it works

- The clipboard goes on a **bulk stream** of its own, next to the stream with
  the keys ([link.md](link.md#how-it-works)). QUIC sends the keys first, so a
  large picture never delays typing or the pointer. Each PC opens its bulk
  stream the first time it sends something; file transfer will use it too.
- `ClipboardSync` in `engine/core` decides what to send. It remembers the
  clipboard's change count when it last read or wrote it, and what the PCs last
  exchanged, so what arrived is never sent straight back.
- **Windows** reads and writes the clipboard from a hidden window of its own
  ([windows-capture.md](windows-capture.md)). A PNG also goes on the clipboard
  as a bitmap, so that apps that do not know PNG can paste it.
- **Ubuntu** has no window, and GNOME on Wayland lets only the focused window
  use the clipboard. EdgeCross uses the clipboard of the RemoteDesktop portal
  session it already has for input ([linux-injection.md](linux-injection.md)).
  It works while that session is shared.

## What to check

- [ ] Text copied on Windows pastes on Ubuntu after crossing the edge, and the
      other way round.
- [ ] A screenshot (Win+Shift+S) pastes into an image editor on Ubuntu, and a
      picture copied in Firefox on Ubuntu pastes into Paint.
- [ ] A copy from a password manager (KeePassXC, Bitwarden) does not arrive.
- [ ] Copying a picture over 10 MB shows one notification and keeps the other
      PC's clipboard.
- [ ] Typing on Ubuntu right after copying a large picture on Windows is not
      delayed.
- [ ] With sharing off on either PC, nothing arrives in either direction.
