# Keyboard and mouse capture on Windows

On the PC with the keyboard and mouse, EdgeCross captures all input. When the
cursor is on another machine (**remote mode**), local apps must not see the
input, and the input must be sent to the other machine instead (issue #5).

## How it works

- **Hooks.** The engine installs low-level hooks (`WH_KEYBOARD_LL`,
  `WH_MOUSE_LL`) on a dedicated thread with its own message loop. Windows
  silently removes a low-level hook that takes too long to answer (about 1 s,
  the `LowLevelHooksTimeout` registry value). Each hook call therefore only:
  - updates the remote-mode state;
  - puts the event in a fixed-size queue.

  The network layer takes events from the queue on another thread. Slower work,
  such as hiding the cursor, is posted to the hook thread's message loop and
  runs after the hook call has returned. The engine measures the slowest hook
  call; it is a few microseconds.
- **Normal mode** passes events through untouched, except hotkeys and the
  movement that crosses a screen edge.
- **Remote mode** suppresses every event and forwards it (`engine/core`
  `RemoteModeSwitch`). Scroll Lock stays local (see below), and two rules make
  sure no key gets stuck:
  - Keys and buttons that were held when remote mode started are released
    locally.
  - Leaving remote mode releases on the other machine whatever is still held
    there.
- **Screen edges.** With a [monitor layout](link.md#5-describe-the-monitor-layout),
  pushing the cursor past an edge that touches the other machine's monitor
  enters remote mode. The hook sees it because Windows reports the position the
  mouse would reach before it stops the cursor at the edge.
- **Hotkey.** Ctrl+Alt+F12 enters and leaves remote mode, with or without a
  layout. Either Ctrl and either Alt work. The
  hotkey itself is never passed on or forwarded. With a
  [link](link.md), it only enters remote mode while the other PC is connected,
  and losing the connection leaves remote mode.
- **Cursor.** On entering remote mode, the cursor is hidden and held at the
  centre of the primary monitor:
  - Each system cursor is replaced with a blank one. Apps that draw their own
    cursor (a web page with a custom cursor, for example) may still show it at
    the centre.
  - Leaving remote mode restores the user's cursors (`SPI_SETCURSORS`) and puts
    the cursor back where it was, or where it crossed the edge. If the engine
    crashed while the cursor was hidden, the next capture restores it at
    startup.
- **Mouse movement** is the distance between where Windows would put the
  cursor and where it is now:
  - Windows has already applied its pointer acceleration, so movement feels
    the same as local use (D16).
  - Measuring from the real cursor position, not the hold point, keeps the
    distance right even if another program moves the cursor.
  - Hooks report physical pixels, but the engine is not DPI-aware. Cursor code
    therefore switches to per-monitor DPI awareness, so both use physical
    pixels on scaled displays.
- **Keys** are captured as physical keys: the hardware scan code (plus the
  extended flag) is mapped to a USB HID usage (`engine/core/scancode.cpp`),
  which is the wire format (D9). Keys EdgeCross does not know, such as media
  keys, stay local in normal mode and are dropped in remote mode. Scroll Lock
  always stays local: it locks the cursor to the current machine.
- **Monitors** are read in physical pixels, like the mouse hook's positions, and
  named as Windows names them (`DISPLAY1`). Their size in millimetres comes from
  the display driver.
- **Injected input.** Input that a program injected (`SendInput`, PowerToys
  remaps, the on-screen keyboard) is never captured or forwarded, so EdgeCross
  never captures input that it or another tool generated. In remote mode it is
  still kept from local apps.
- **Mouse buttons:** left, right, middle, back and forward.
- **Wheel:** both wheels, in 1/120ths of a click, so high-resolution wheels
  stay smooth.
- **Logs** and the test command record event counts only, never which keys
  were pressed (D26).

## Known limitations

These are Windows rules that apply to every program without special
privileges:

- **Ctrl+Alt+Del** always goes to Windows. While its screen is shown, nothing
  is captured.
- **The lock screen and UAC prompts** run on a secure desktop that hooks
  cannot see.
- **Elevated apps:** while an app running as administrator has focus, its
  input is not captured. If that keeps you from reaching Ubuntu, both PCs say
  so ([problems.md](problems.md#an-app-running-as-administrator-is-in-front)).
- **Apps that confine the cursor** (`ClipCursor`), such as games and
  game-streaming clients, stop the cursor from being held at the centre while
  they are in the foreground.
- **Pens, touch screens and remote desktop sessions** report absolute
  positions, so in remote mode they produce large jumps. Use a mouse or
  touchpad.
- **Scroll Lock pressed in an elevated app** changes its light without EdgeCross
  noticing, so from then on the light and the lock disagree. Press it once more
  while an elevated app has focus, or restart the engine.
- **Very fast flicks** can be cut short at the edge of the primary monitor,
  because the cursor is held at its centre.

A Windows system service could lift the ones about the secure desktop and
elevated apps later (D9).

A safety net: hooks belong to the engine process. If it exits or crashes, all
input goes back to Windows at once. Ctrl+Alt+Del always works.

The hidden cursor is a session-wide setting:
- Closing the console window, logging off or shutting down gives the capture
  time to restore it.
- After a crash it stays hidden until EdgeCross captures again, which restores
  it at startup. Signing out and in also restores it.

## Trying it

```powershell
build\windows\engine\app\Release\edgecross-engine.exe --capture-test
```

1. Press **Ctrl+Alt+F12**:
   - The cursor disappears.
   - Typing, clicking and scrolling do nothing locally.
   - Every second, the console prints how many events would be forwarded.
2. Press **Ctrl+Alt+F12** again. The cursor comes back where it was, and input
   works normally.
3. Hold **Shift**, press Ctrl+Alt+F12, then release Shift and press it again.
   No key stays stuck.
4. The test stops by itself after 60 seconds (`--seconds <n>` changes this),
   leaving remote mode. Ctrl+C stops it early, but only outside remote mode.

The summary shows the slowest hook call in microseconds.

### Automated tests

- The remote-mode rules and the scan code table are unit-tested in
  `engine/core/tests`.
- The real hooks have tests in `engine/platform/windows/tests`
  (`windows_capture_test.cpp`). These inject real input into the desktop: they press F23 and F24, nudge the pointer and
  the wheel, and briefly hide and hold the cursor. They therefore run only on
  request:

  ```powershell
  $env:EDGECROSS_INPUT_TESTS = "1"; ctest --preset windows -R WindowsCapture
  ```

  They skip themselves when another app confines the cursor.
- The shared clipboard's tests that use the real clipboard (`windows_clipboard_test.cpp`) replace what you copied,
  so they run only when `EDGECROSS_CLIPBOARD_TESTS` is `1`; they put copied text back, but not images.
