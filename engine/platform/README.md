# engine/platform

OS-specific input and display code, one folder per OS (`windows/`, `linux/`,
later `macos/`), all behind shared interfaces that `engine/core` defines:

- capture keyboard and mouse (Windows hooks / Raw Input; Linux InputCapture portal)
- inject keyboard and mouse (Linux RemoteDesktop portal + libei; Windows SendInput)
- list monitors and watch for changes
- clipboard

`fake/` implements them on every OS without any real input, for tests (issue #8,
see [docs/testing.md](../../docs/testing.md)).

- `linux/`: input injection through the RemoteDesktop portal and libei (issue #4,
  see [docs/linux-injection.md](../../docs/linux-injection.md)).

- `windows/`: keyboard and mouse capture with low-level hooks, and remote mode
  (issue #5, see [docs/windows-capture.md](../../docs/windows-capture.md)).
