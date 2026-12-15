# The background engine

`edgecross-engine` runs in the background without a window, shares the keyboard
and mouse, and shows a tray icon (issue #3, design decision D13). The settings
app is a separate program: opening or closing it never interrupts sharing.

## Starting it

Run `edgecross-engine` without arguments. To start it whenever you sign in, run
this once:

```sh
edgecross-engine --autostart on       # or: off, status
```

| OS | What this changes |
|----|-------------------|
| Windows | The value `EdgeCross` under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`. Task Manager lists it under *Startup apps*, where you can also switch it off |
| Ubuntu | The file `~/.config/autostart/edgecross-engine.desktop` |

It starts the program from where it is now, so run the command again after
moving it. Until the installers (issue #17) and the settings (issue #14) do it
for you, nothing is changed without this command.

Only one engine runs per user. A second one ends at once with exit code 2, also
with `--link` ([ipc.md](ipc.md#engine-exit-codes)). (`--endpoint` gets around this,
for tests.)

## What it shares

The engine shares with the PCs it is paired with ([pairing.md](pairing.md)).
It keeps its files in the settings folder:

| OS | Settings folder |
|----|-----------------|
| Windows | `%APPDATA%\EdgeCross` |
| Ubuntu | `~/.config/edgecross` |

Until a PC is paired, the tray says *Not set up yet*; sharing starts right after
pairing. If something is wrong, for example with the optional settings in
`link.json`, it tries again every 10 seconds. Changes to `link.json` need a
restart.

## The tray icon

Two screens that touch, like the two PCs on your desk:

| Icon | Meaning |
|------|---------|
| Faint | Not connected, or not set up yet |
| Clear, with a blue edge between the screens | Connected |
| With a red dot | Something keeps the PCs from sharing; the menu says what ([problems.md](problems.md)) |

On Windows, a click opens the settings and a right click the menu. Windows hides
new icons behind the **^** at first; drag it onto the task bar to keep it in
sight. On Ubuntu, a click opens the menu.

| Menu item | What it does |
|-----------|--------------|
| *Connected to …* | The status, for example also *Controlling …* and *Controlled by …* |
| What happened? | Only with a problem: opens a window that explains it ([problems.md](problems.md)) |
| *The fix*, such as *Try again* | Only with a problem that the engine can fix itself |
| Keep the cursor on this screen | Locks the pointer to the PC it is on, like Scroll Lock. It works on both PCs while they are connected, and shows the same on both |
| Open settings | Opens the settings app, or brings it to the front |
| Quit EdgeCross | Stops the engine until you start it or sign in again |

On GNOME, tray icons need the *AppIndicator and KStatusNotifierItem Support*
extension, which Ubuntu includes. Without it everything else still works, and
`pkill -f edgecross-engine` stops the engine.

## How it works

- **One thread runs the link** (the main one); the tray icon and the local API
  each have their own. The tray only leaves requests, which the link's loop
  picks up.
- **The lock** is kept by the Windows PC, which decides about switching. It
  tells the other PC after every change with a `Lock` message; Ubuntu's menu
  item sends the same message as a request. Windows also switches Scroll Lock's
  light, unless an app that runs as administrator is in front. Engines
  without this message skip it, so the protocol version stays the same.
- **Problems.** If sharing cannot go on, the engine keeps running, shows why
  on both PCs and offers a fix ([problems.md](problems.md)). It tries again
  every 10 seconds, because the PC that is controlled may have no mouse of its
  own to click *Try again*. Right after the login, for example, GNOME's portal
  may not be there yet. It does not do that after you declined, ignored or
  stopped remote control: that would open GNOME's dialog over and over. Then
  *Ask Ubuntu again* on Windows starts it.
- **Ubuntu's lock screen.** GNOME ends remote control when the screen is locked.
  The engine waits until it is unlocked and then shares again without asking.
- **No window on Windows.** The program is a console program, so that commands
  such as `--link` can print. Its manifest tells Windows not to open a console
  window for it (`consoleAllocationPolicy`, Windows 11 24H2 and later; before
  that, a console window stays open while the engine runs).
- **The end of the session.** When you sign out, Windows tells the tray's window,
  and Ubuntu sends a signal. Both end the engine cleanly, so no key stays held
  on the other PC and the cursor comes back.
- **The tray on Ubuntu** is a `StatusNotifierItem` with a `com.canonical.dbusmenu`
  menu, spoken directly over D-Bus. This avoids a dependency on GTK.

## What to check by hand

`python tools/background_engine_test.py` and the unit tests cover the rest.

- [ ] Turn autostart on and sign out and in again, on both PCs: the icon
      appears, no window opens, and the PCs connect.
- [ ] The icon is easy to see on a light and a dark task bar, and at 100% and
      200% scaling.
- [ ] *Keep the cursor on this screen* works from both PCs, and Scroll Lock's
      light follows.
- [ ] *Open settings* brings an open settings window to the front.
- [ ] Close the settings app while controlling Ubuntu: nothing is interrupted.
- [ ] Lock Ubuntu's screen while connected, then unlock it on its own keyboard:
      within a few seconds the PCs are connected again, without a dialog.
- [ ] Sign out of Windows while controlling Ubuntu: no key stays held there.
