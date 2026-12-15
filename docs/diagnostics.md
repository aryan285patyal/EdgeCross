# Logs and diagnostics

EdgeCross keeps a short log on each computer, for you and for bug reports. It
sends nothing anywhere: there is no telemetry and no crash reporting.

## The log

The engine writes one line for each thing that happens to the link:

```
2026-12-15T09:30:00.123Z info Connected to Ubuntu.
2026-12-15T09:30:04.881Z info Switched to Ubuntu.
2026-12-15T09:31:10.002Z info Switched back from Ubuntu.
2026-12-15T09:40:55.310Z warning Ubuntu cannot take input. (on the other device)
```

It records starting and stopping, connections, switches between the
computers, the lock, pairing (never the code), problems and errors. It never
records key codes, typed text, mouse positions or the clipboard: the code that
handles input does not write to the log at all.

| | Windows | Ubuntu |
| --- | --- | --- |
| Folder | `%APPDATA%\EdgeCross\logs` | `~/.config/edgecross/logs` |

`engine.log` holds the newest lines. When it reaches 1 MiB it becomes
`engine.1.log`, the old `engine.1.log` becomes `engine.2.log`, and the oldest
is deleted, so the logs never take more than 3 MiB. Times are UTC.

## Export diagnostics

Settings → Diagnostics → **Export diagnostics…** saves one JSON file to attach
to a bug report. It holds:

- the versions of the engine, the app, Electron and the operating system;
- how many computers are paired;
- `link.json` and `layout.json`;
- the logs.

Before it is saved, the names of the computers become "this PC", "PC 1",
"PC 2"…, IP addresses become `<address>` and your home folder becomes `~`.
`paired.json` (with the certificates) and the local API key are left out. The
file is only saved where you choose; read it before you send it if you like.

The local API method is `diagnostics.export` ([ipc.md](ipc.md)).

## What to check

- [ ] After connecting and switching a few times, `engine.log` shows each
      connection and switch, and nothing you typed.
- [ ] The exported file names no computer and no address.
