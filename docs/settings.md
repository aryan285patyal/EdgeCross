# Settings

The Settings screen changes how the pointer switches between the PCs. Every
change is saved to `link.json` and used at once: the engine does not restart
and the link stays up.

## Switching

These options live on the PC with the keyboard and mouse (Windows). On Ubuntu
the screen says so and shows only the clipboard and start options.

| Option | What it does | `link.json` key |
| --- | --- | --- |
| Dead corner | How many pixels at both ends of an edge never switch, so corners stay easy to reach. 0 to 200; the default is 20. | `dead_corner` |
| Lock key | The key that keeps the pointer on the PC it is on: Scroll Lock (the default), Pause, or none. The Scroll Lock light shows the lock only for Scroll Lock. | `lock_key` |
| Hotkeys | Jump straight to one PC, such as Ctrl+Alt+2. Empty means none. | `hotkeys` |
| Pointer speed | How fast the pointer moves on each other PC, from 0.25× to 4×. 1× moves it as far on the desk as on this PC. | `speed` |

A hotkey the engine refuses, such as one that is taken, shows the reason under
its field and is not saved. Sliders save once they rest.

## Clipboard

"Share the clipboard with the other computer" turns the shared clipboard on
(the default) or off on this PC ([clipboard.md](clipboard.md)). With it off,
this PC sends nothing and ignores what the other one sends. `link.json` key:
`share_clipboard`.

## Start

"Start EdgeCross when I sign in" turns autostart on or off: the Run key on
Windows, `~/.config/autostart/edgecross-engine.desktop` on Ubuntu.

## In link.json

The screen writes the keys next to what is already in the file and keeps the
rest as it is:

```json
{
  "device_name": "Windows",
  "dead_corner": 10,
  "lock_key": "Pause",
  "hotkeys": { "Windows": "Ctrl+Alt+1", "Ubuntu": "Ctrl+Alt+2" },
  "speed": { "Ubuntu": 1.5 },
  "share_clipboard": false
}
```

A speed of 1 is not written. `dead_corner` inside `layout` still works, but the
one at the top wins. The file is replaced in one step, so a crash never leaves
half of it.

If `link.json` cannot be used, the screen shows why above the defaults. If it is
not a JSON object, nothing is saved until you fix or delete it. A change that
would make the file invalid is refused with the reason, and the file stays as
it was.

## What to check

- [ ] Moving the dead corner slider changes where the pointer stops crossing,
      without reconnecting.
- [ ] With the lock key set to Pause, Pause locks and Scroll Lock does nothing.
- [ ] A new hotkey works at once; a taken one shows why next to the field.
- [ ] At 2× the pointer crosses Ubuntu's screen in half the hand movement.
- [ ] The start option survives signing out and in.
- [ ] Turning the clipboard off on either PC stops copies in both directions
      at once.
