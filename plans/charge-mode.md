# Charging mode for p3s (userspace)

2026-12-24. The worker builds and tests offline on the laptop. The lead installs it on the phone. The worker must NOT contact the phone.

## Goal
Power-off with the USB cable in always restarts the phone (measured; clearing INST_ACOK_EN in the kernel did not stop
it). When a boot is a cable start after a power-off, hold before the desktop session and show a battery screen.
Power key: continue to Denial. Unplug: power off. Every error must end in a normal boot.

## Facts (measured on the phone)
- Kernel log line, once per boot: `... reset_reason: PMU RST_STAT=0x80010000(0) INFORM2=0x70000000(0) INFORM3=0x25b7ce71(0) PMIC PWRONSRC=0x20(0) OFFSRC1=0x10(0/clr:0) OFFSRC2=0x00(0/clr:0) 0x1B=0xd2(0)`
  | Boot | RST_STAT | PWRONSRC | OFFSRC1 |
  |---|---|---|---|
  | after power-off, cable in | 0x80010000 | 0x20 or 0x04 | 0x10 |
  | after power-off, power key | 0x80010000 | 0x01 | 0x10 |
  | warm reboot, cable in | 0x40000000 | 0x04 | 0x00 |
  | reboot to recovery | not recorded | 0x01 | 0x00 |
- `/dev/fb0`: simpledrm, 1440x3200, 32 bpp (XRGB8888, little endian), stride 5760. fbcon owns it on tty1.
- Backlight `/sys/class/backlight/s6e3had-backlight` (`brightness`, `max_brightness` 2047, `bl_power`). OLED.
- Input names: `pmic-keys: KEY_POWER` (code 116), `s6sy761` (touch). Event numbers may change: match by name.
- `/sys/class/power_supply/max77705-charger/online`, `/sys/class/power_supply/max170xx_battery/{capacity,status}`.
- Python 3 without PIL. systemd 262. logind already ignores the power key.
- `denial-p3s.service` and its fallback `niri-p3s.service` both `Requires=` and `After=` `p3s-niri-pre.service`, a
  oneshot that writes a boot-loop marker. Charging mode must finish before that service starts.
- `p3s-idle` writes `/var/lib/p3s/idle.trying` and removes it after 120 s. A marker left at power-off makes the next
  boot skip deep idle.
- sshd, p3s-idle and p3s-charge start independently and must keep doing so.

## Files (all new, under `staging/charge-mode/`)
1. `p3s-charge-mode`: Python 3, standard library only, installed as `/usr/local/bin/p3s-charge-mode`.
2. `p3s-charge-mode.service`: `Type=oneshot`, no RemainAfterExit, `TimeoutStartSec=infinity`,
   `Before=p3s-niri-pre.service`, `After=systemd-user-sessions.service p3s-gpu-init.service`,
   `Conflicts=getty@tty1.service`, `ConditionPathExists=!/etc/p3s-no-charge-mode`, output to the journal. No [Install].
3. `p3s-niri-pre-charge-mode.conf`: drop-in for `p3s-niri-pre.service.d/`, with `Wants=` and `After=`
   `p3s-charge-mode.service`. Never `Requires=`: a failure must not stop the desktop.
4. `test_charge_mode.py`: unittest, runs on the laptop.
5. `README.md`: short; what it does, install, disable (`touch /etc/p3s-no-charge-mode`), leave it over ssh
   (`systemctl stop p3s-charge-mode`), uninstall.

## Behaviour of `p3s-charge-mode`
1. Parse the LAST `reset_reason:` line of `dmesg`, falling back to `journalctl -k -b 0`. Enter only if RST_STAT bit 31 is set, OFFSRC1 is
   non-zero, PWRONSRC bit 0 is clear, PWRONSRC has 0x04 or 0x20, and charger `online` is 1. Otherwise log one line and exit 0.
2. Run at most once per boot: create `/run/p3s-charge-mode.done` on entry; if it exists, exit 0.
3. Open and EVIOCGRAB the power key. If it cannot be opened, exit 0 (never hold without a way out). Open touch if present;
   its absence is not an error.
4. Save `brightness` and `bl_power`. Put tty1 in KD_GRAPHICS so fbcon stops drawing. Draw black, a battery outline filled
   to the percentage, the number in large digits, a charging mark when status is Charging or Full, and a small line
   "Hold off: unplug / Power: start". Built-in bitmap font. Read geometry from sysfs; do not hard-code it.
   Brightness about 10 % of max.
5. Show the screen for 10 s, then draw black and set `bl_power` to 4. A touch shows it again for 10 s with fresh values.
   Block in `select` with a 1 s timeout at most; no busy loop, and redraw only when something changed.
6. Power key press AND release (value 1, then 0): log, restore, exit 0. Ignore a release without a press seen here.
7. Unplugged on 5 checks in a row, 1 s apart. "Unplugged" is ONE predicate function on the config object (default:
   charger `online` = 0); whether that attribute really flips is being measured, so tests must inject the predicate and
   nothing else may read `online` directly. Then: restore the screen settings, remove `/var/lib/p3s/idle.trying` (this
   boot ended cleanly), `sync`, `systemctl --no-block poweroff`, then stay blocked until SIGTERM so the desktop does not
   start. If the cable is back before the 5th check, carry on.
8. SIGTERM, SIGINT or any exception: restore brightness, bl_power, KD_TEXT and the grab, log the traceback, exit 0.
   Restore must be idempotent and each step independent of the others failing.
9. All paths come from one config object so tests can use a temporary directory. `--check` prints the decision and exits
   without touching the hardware. `--demo SECONDS` shows the screen regardless of the boot reason, never powers off, and ends
   after SECONDS or on the power key.

## Steps and checks
1. Write the parser and decision; test each table row, a malformed line, no line, and charger offline.
2. Write drawing into a plain bytearray or file; test bounds and stride, and render 0, 7, 99 and 100 % to PPM or PNG files.
3. Write the event loop with injected clock, events and power-off command; test: power key continues, stray release
   ignored, touch wakes, blanks after 10 s, 5 s unplug powers off, 3 s unplug does not, missing key device exits 0,
   exception restores everything.
4. Units: `systemd-analyze verify` where the laptop allows it.
Check: `python3 -m unittest` in `staging/charge-mode/` passes and finishes in well under a minute (fake the clock, no
real sleeps). `python3 -m py_compile` is clean.

## Lead: on the phone
`--check`, a `bl_power` 4 then 0 round trip by hand (if the panel stays dark, drop `bl_power` and use black at minimum
brightness), then `--demo` while Denial is stopped, then install, then a normal reboot (must go straight to Denial), then
power-off with the cable in (must hold), power key (must reach Denial), `systemctl stop p3s-charge-mode` over ssh
from the held state (must reach Denial), and unplug from the held state (must stay off). Power-off on a powered monitor is untested.
Always wait for `/var/lib/p3s/*.trying` to clear before a reboot. Rollback: remove the drop-in, `systemctl daemon-reload`.
