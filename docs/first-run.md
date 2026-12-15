# First-run setup

The first time EdgeCross opens, it walks through what each computer needs
before it can share: the system prompts, explained before they appear, and
pairing. It takes about two minutes on each computer.

| Step | Windows | Ubuntu |
| --- | --- | --- |
| 1 | Welcome: what this PC will do | Welcome: what this computer will do |
| 2 | **Windows Firewall**: explains the prompt, then "Ask Windows now" looks for computers on the network, which makes Windows ask. Choose Allow on private networks. | **GNOME remote control**: explains the dialog that appears right after pairing. Choose Share and let it remember the choice. |
| 3 | Pairing: show a code or enter the other computer's ([pairing.md](pairing.md)) | Pairing |
| 4 | Ready: "Arrange the monitors" opens the [Layout screen](layout.md) | Ready |

## When a prompt was denied

- **Firewall**: Windows asks only once. The step says how to allow EdgeCross
  afterwards (Windows Security → Firewall & network protection → Allow an app
  through firewall → Private) and "Ask again" looks for computers again.
- **GNOME**: the last step shows the problem with its fix, "Try again", which
  asks GNOME again ([problems.md](problems.md)).

## Once only

The setup is remembered in the app's own folder (`setup.json`), not in the
engine's settings. It is not shown after an update when the engine is already
paired. "Skip the setup" ends it for good; choosing another screen in the
navigation only puts it away until the app opens next time. Settings → Setup →
"Run the setup again" shows it once more.

## What to check

- [ ] On a fresh install the setup opens instead of the Devices screen.
- [ ] On Windows, the firewall prompt appears only after "Ask Windows now".
- [ ] On Ubuntu, declining GNOME's dialog shows "Try again" on the last step,
      and choosing it asks again.
- [ ] After "Arrange the monitors", the Layout screen opens, and the setup does
      not come back after restarting the app.
