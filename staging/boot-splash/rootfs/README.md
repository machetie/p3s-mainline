# Root filesystem parts of the boot animation (install by hand)

| File here | Goes to on the phone | Change |
|---|---|---|
| `p3s-charge-mode` | where the installed `p3s-charge-mode` is (see its unit's `ExecStart`) | SIGTERM the splash before taking the screen |
| `p3s-niri-pre` | where the installed `p3s-niri-pre` is (see `p3s-niri-pre.service`) | SIGUSR1 in `skip()` and before the reboot |
| `p3s-splash-text` | `/usr/local/bin/p3s-splash-text` (mode 0755) | new |
| `getty@tty1.service.d/p3s-splash.conf` | `/etc/systemd/system/getty@tty1.service.d/` | new: the `OnFailure=` path ends in text |

Then `systemctl daemon-reload`. A failed Denial starts niri (`OnFailure`), which takes the VT and ends the splash; a
failed niri starts `getty@tty1`, whose drop-in brings text back. A unit skipped by a condition or a failed dependency
ends with the splash's own 30 s limit.
