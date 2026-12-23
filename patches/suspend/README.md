# Suspend series (suspend-to-idle first)

Analysis: `orchestration/artifacts/71-suspend.md`. **Untested on the phone.**

Base: `07f5db54a` (merged5). Branch `suspend`, worktree `src/wt-suspend` on <build-host>.

| Patch | Content |
|---|---|
| 0001 | the uncommitted merged6 changes, unchanged. **Skip it when applying onto a tree that already has them** |
| 0002 | omnipha `2e219561b`: PMIC IRQ domain, RTC alarm wake, power key rework |
| 0003 | `p3s_suspend.config`: PM_DEBUG, DPM watchdog |
| 0004 | no PSCI `SYSTEM_SUSPEND` on Exynos 2100 (no `deep`; `mem` means s2idle) |
| 0005 | idle handshake armed: refuse sleep and CPU offline (`exynos_pmu.exynos2100_c2_s2idle=Y` allows s2idle) |
| 0006 | s6sy761 touch resume with the rails still on |
| 0007 | PMIC IRQ quiesced at shutdown; IRQ setup failure no longer drops the power-off handlers (**apply with 0002**) |

Outside the series:
- `p3s_dpkms-pm.diff`: for the out-of-tree module (apply to the `p3s_dpkms` source directory).
- `p3s-suspend-hook`: unloads brcmfmac across sleep.
- `p3s_dp`: no change. Unload it, or unplug the dock, before suspending.

Build: merge `arch/arm64/configs/p3s_suspend.config` into the config
(`scripts/kconfig/merge_config.sh -m -O $O $O/.config $SRC/arch/arm64/configs/p3s_suspend.config`, then `olddefconfig`).
It sets `CONFIG_EXPERT=y`, needed by `DPM_WATCHDOG`; check `diffconfig` once.

TODO (tickets in artifact 71): brcmfmac D3, deep sleep, UFS hibern8, `p3s_dp` suspend, panfrost resume.

## On-phone test plan (safest first)

Patch 0002 moves the PMIC interrupt (power key) under a new IRQ domain and touches the regulator driver that
also does power-off. Keep the rollback image ready.

### Rules
- Battery above 50 %, on a table, fan on, owner present: the only cure for a dead s2idle may be the battery.
- Watchdog: `s3c2410_wdt` stops in its suspend callback and restarts on resume, so systemd's 30 s
  `RuntimeWatchdogSec` does **not** need changing and will not reset a sleeping phone. It also means a hang
  while asleep is not recovered. The DPM watchdog panics after 60 s in a stuck device callback; it does not
  cover `s2idle_loop()`.
- Do not arm the idle handshake: disable `p3s-idle.service` and reboot. `cat /sys/module/exynos_pmu/parameters/exynos2100_c2` must say `N`.
- Stop at the first failed step. Reboot after any failed suspend before going on.
- Make sure the wake press cannot power the phone off: `HandlePowerKey=ignore` in logind (default is `poweroff`)
  and no compositor binding on the power key. Otherwise a good wake looks like a crash.

### 0. Boot checks, awake
```
cat /sys/power/state /sys/power/mem_sleep /sys/power/pm_test   # freeze mem | [s2idle] | [none] ... freezer
dmesg | grep -iE 's2mps|rtc'; grep -i s2mps /proc/interrupts
cat /sys/class/rtc/rtc0/device/power/wakeup                    # enabled
echo 0 > /sys/class/rtc/rtc0/wakealarm; echo +10 > /sys/class/rtc/rtc0/wakealarm; sleep 12; grep -i s2mps /proc/interrupts
```
Press the power key and volume keys: events in `evtest`, the PMIC count rises. Check once that power-off still powers off.
**Stop** if `deep` is listed, the alarm IRQ count does not rise, the power key is dead or there is an IRQ storm.

### 1. Setup for all following steps
```
echo N > /sys/module/printk/parameters/console_suspend    # CMDLINE_FORCE, so no_console_suspend cannot be passed
echo 1 > /sys/power/pm_debug_messages; echo 1 > /sys/power/pm_print_times
modprobe -r brcmfmac_wcc brcmfmac
sync
```
Unplug the dock; run from a root shell that survives a USB drop (`systemd-run` or `nohup sh script`), logging to a file and `sync`.

### 2. `pm_test` levels (no sleep; each waits 5 s and resumes)
```
echo freezer > /sys/power/pm_test; echo freeze > /sys/power/state; echo rc=$?; grep . /sys/power/suspend_stats/*
# check, then repeat with "devices", then "platform"
echo none > /sys/power/pm_test
```
`processors` and `core` are refused for `freeze` (`Unsupported test mode`).
Expect `PM: suspend entry (s2idle)`, `Freezing user space processes`, `suspend debug: Waiting for 5 second(s).`,
`PM: suspend exit`. After each: screen, touch (`evtest`), power key, USB gadget, `dmesg | grep -iE 'error|fail|timeout|hibern8'`.
**Stop** on: any `failed to suspend`/`failed_resume`, `hibern8 exit failed`, I/O errors, dead touch, a WARN.

### 3. First real s2idle, alarm wake
```
rtcwake -m freeze -s 20
```
Expect `PM: suspend-to-idle`, after about 20 s `PM: resume from suspend-to-idle`, `PM: suspend exit`,
`suspend_stats/success` incremented. `pm_wakeup_irq` shows the parent PMIC interrupt, shared by RTC and power key:
tell them apart by the child counts (`s2mps23-rtc`, key) in `/proc/interrupts` before and after.
If nothing comes back after 90 s, press the power key once; wait 2 more minutes (a DPM watchdog panic reboots);
only then force off. **Stop** and collect pstore.

### 4. Power key, then USB
`rtcwake -m freeze -s 120`, press the power key after 10 s. Repeat and plug a charger/USB cable instead
(MAX77705 wake is inferred). Then 10 cycles of `rtcwake -m freeze -s 20`. Note early wakes and their `pm_wakeup_irq`.

### 5. Options, one at a time
- Without unloading brcmfmac: `pm_test=devices` only, to reproduce T1.
- `p3s_dpkms` with the diff loaded: `pm_test=devices`, then one real cycle, monitor attached.
- UFS hibern8 fails: note `grep . /sys/bus/platform/devices/13100000.ufs/{spm,rpm}_lvl` and report; do not change blind.
- Handshake armed with `exynos2100_c2_s2idle=Y`: last, after many good cycles. All 8 cores may power down together.
- Never: offline a CPU while armed; write `deep`.

### Capture after every step
`journalctl -k -b`, `/sys/power/suspend_stats/`, `/proc/interrupts`, `/sys/kernel/debug/wakeup_sources`; after a
reset `/sys/fs/pstore/*` (the ramoops console survives a watchdog or panic reboot, not a battery pull). The USB
gadget (ssh, ttyGS0) drops during suspend; this is expected.
