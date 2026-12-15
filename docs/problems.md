# Problems and how to fix them

When something keeps your PCs from sharing the keyboard and mouse, EdgeCross
tells you on both PCs, if they can still reach each other (issue #9, design
decisions D17 and D24):

1. A **notification** of the OS gets your attention: a Windows notification,
   or one in GNOME's top bar.
2. **Clicking it** opens a small EdgeCross window that says what happened and
   where, with a **Fix it** button. *What happened?* in the tray menu opens the
   same window.
3. The **tray icon** gets a red dot, and its menu shows the problem and the fix.

A problem is announced once. EdgeCross keeps trying in the background, and only
notifies again after sharing worked in between, or when the problem changes.
The window follows along: it says *Everything works again* once the problem is
over.

## The problems

| Problem | Shown on | Fix it |
|---------|----------|--------|
| [The connection was lost](#the-connection-was-lost) | both PCs | Try again |
| [Update EdgeCross](#update-edgecross) | both PCs | Get the update |
| [Remote control was not allowed](#remote-control-was-not-allowed) | Ubuntu, and Windows | Ask again |
| [Remote control was stopped](#remote-control-was-stopped) | Ubuntu, and Windows | Start again |
| [Remote control is not available](#remote-control-is-not-available) | Ubuntu, and Windows | Try again |
| [An app running as administrator is in front](#an-app-running-as-administrator-is-in-front) | Windows, and Ubuntu | Learn more |
| [EdgeCross cannot share the keyboard and mouse](#edgecross-cannot-share-the-keyboard-and-mouse) | the PC with the problem | Try again |

### The connection was lost

The PCs were connected, and the connection broke: a PC went to sleep, the
network changed, or the other PC stopped answering. The keyboard and mouse work
on Windows again at once (the cursor always comes back to the PC with the
mouse). EdgeCross connects again by itself as soon as it can; *Try again*
connects right away.

Closing EdgeCross on the other PC on purpose is no problem, and shows none.

### Update EdgeCross

Both PCs need versions that work together. The notification names the PC to
update; *Get the update* opens the
[latest release](https://github.com/aryan285patyal/EdgeCross/releases/latest).

### Remote control was not allowed

GNOME asks once whether EdgeCross may control Ubuntu. The answer was no, or
nobody answered in time. EdgeCross does not ask again by itself, so that the
dialog does not come back over and over.

- On Ubuntu, *Ask again* opens GNOME's dialog: choose **Share**.
- On Windows, *Ask Ubuntu again* opens the dialog on Ubuntu's screen. You need
  Ubuntu's own mouse or keyboard to answer it.

### Remote control was stopped

Remote control was stopped in GNOME's top bar, or the session that allowed it
ended. *Start again* starts it, on Ubuntu or from Windows as above; GNOME may
ask again.

When Ubuntu's screen locks, GNOME ends remote control too. That is no problem:
EdgeCross waits until the screen is unlocked and then shares again by itself.

### Remote control is not available

GNOME's remote control needs a GNOME session on **Wayland**: on the login
screen, choose *Ubuntu*, not *Ubuntu on Xorg*. Right after the login GNOME may
need a moment, so EdgeCross tries again every 10 seconds by itself.
[linux-injection.md](linux-injection.md) explains how to check the portal.

### An app running as administrator is in front

Windows does not let a normal program see the keyboard and mouse while an app
running as administrator is the active window (for example Task Manager, or an
installer). The cursor then cannot cross to Ubuntu. Click another window, or
close the app; the problem goes away by itself. A Windows system service will
fix this later (D9).

Working in such an app is no problem, and shows none. EdgeCross only says so
when the input did not reach it while you were controlling Ubuntu or the cursor
was at the edge that leads there. It checks four times per second and needs two
checks in a row, so it takes up to a second. If you were controlling Ubuntu, the
cursor comes back to Windows, where the input goes anyway. The problem stays
until no such app is in front, or EdgeCross sees input again.

Two cases go unnoticed or are mistaken:

- With only hotkeys and no layout, nothing shows that you wanted to switch, so
  the hotkey just does nothing.
- Typing in such an app while the cursor rests on the edge to Ubuntu looks like
  pushing against it, and shows the problem.

### … does not accept this PC

The other PC refused this PC's certificate: the pairing was removed there, or
EdgeCross was set up again there. **Pair again** opens the pairing screen.
Remove the other PC on this one first, then pair them again
([pairing.md](pairing.md)).

### EdgeCross cannot share the keyboard and mouse

Something on this PC is not set up, for example `link.json` has a mistake
([pairing.md](pairing.md#files)), or the Windows PC does not know where the
paired PC is. The window shows the exact reason. EdgeCross tries again every 10
seconds.

## How it works

- **The engine decides** about problems; the settings app only shows them. Each
  problem has a kind, says on which PC it happened, and offers one fix:
  `try-again`, `ask-other-device`, `open-pairing` or `open-link`
  ([ipc.md](ipc.md)).
- **Both PCs know.** Version problems and a lost connection are seen by both
  PCs on their own. Problems that only one PC can see travel in a `Problem`
  message (`proto/edgecross/v1/peer.proto`), and *Ask … again* sends a
  `TryAgain` message back. Older versions skip both messages.
- **Ubuntu stays reachable.** When Ubuntu cannot take input, it keeps the
  connection open instead of closing it, so that Windows can show why and ask
  it to try again. It sends no monitors then, so the cursor never crosses to it.
- **Notifications.** On Windows, the tray icon shows a notification of its own
  (`Shell_NotifyIcon`), which Windows 10 and 11 show as a toast and keep in the
  notification center; quiet hours are respected. On Ubuntu, the engine calls
  GNOME's notification server (`org.freedesktop.Notifications`) over D-Bus. A
  click starts the settings app with `--problem`, which opens the problem
  window, also when the app is already open.

## What to check by hand

- [ ] Decline GNOME's dialog on Ubuntu: both PCs show *Remote control was not
      allowed*; *Ask Ubuntu again* on Windows brings the dialog back on Ubuntu.
- [ ] Stop remote control in GNOME's top bar while controlling Ubuntu: the
      cursor comes back to Windows, and both PCs show the problem.
- [ ] Unplug the network cable while connected: both PCs show *The connection
      to … was lost*, and it goes away when the cable is back.
- [ ] Open Task Manager while connected: both PCs show the problem, and it
      goes away when another window is in front.
- [ ] Click a notification with the settings app closed, and with it open: the
      problem window opens or comes to the front.
- [ ] With Windows' *Do not disturb* on, no notification pops up, but it is in
      the notification center.
