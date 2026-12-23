# 33. DP alt mode at boot, and a battery charge limit

**Nothing here was run on the phone.** No image was booted, nothing flashed, no phone contact. `keys/` and `dp/` untouched.
Source line numbers are `src/wt-extdisp/drivers/usb/typec/max77705_typec.c` at `3de0e3647`.

## 1. Why a monitor attached at boot stays at `altmode 1`

From the source (quoted):
- Line 227: `static int dp_altmode = 1;` with a plain `module_param(dp_altmode, int, 0644)`. No set callback: a write only changes the variable.
- `apply()` starts discovery only here (lines 481-489):
  ```
  if (role == USB_ROLE_HOST && d->ccstat == CC_SINK) {
          if (!d->altmode_state) {
                  d->altmode_state = 1;
                  schedule_delayed_work(&d->altmode_work, msecs_to_jiffies(3000));
          }
  } else {
          d->altmode_state = 0;
  }
  ```
- The work sets `d->altmode_state = 1` again (line 266) just before Discover Identity. Its earlier exits are at
  line 247 (not host+sink) and lines 249-263 (mode 0, or the mode-1 USB-device skip); no reply exits at line 270.

So `altmode 1` means: discovery was scheduled, and either has not run, returned early, or got no Discover Identity reply.
The state is nonzero, so no later interrupt schedules it again. Only leaving host+sink (unplug) resets it to 0.
The tmpfiles write of 2 comes too late to affect a run that already happened, and starts no new one.

Inference (not established): which exit was taken at boot. The work runs 3 s after the built-in driver probes, probably
before systemd-tmpfiles, so with mode 1. Candidates, told apart by `dmesg | grep altmode:`:
| Log line | Meaning | Fixed by the boot default 2? |
|---|---|---|
| `USB devices present, DisplayPort entry skipped` | mode 1 saw a USB device (for example a hub in the monitor) | yes |
| `no Discover Identity reply (N)` | partner or firmware did not answer 3 s after probe | **not necessarily**; use `retry` |

No saved boot log with either line was found in the artifacts.

## 2. Changes (branch `typec-boot`, worktree `src/wt-typec-boot`, commit `fc7d69279`; `extdisp` unchanged)

**(a) Boot default: already works, no code.** `CONFIG_TYPEC_MAX77705=y` (built in), so `max77705_typec.dp_altmode=2`
on the kernel command line applies. But `CONFIG_CMDLINE_FORCE=y`: the boot image and bootloader command lines are
ignored, so it must be in `CONFIG_CMDLINE`. The new build appends it there. The source default stays 1.

**(b) Retry without replug.** New debugfs file `/sys/kernel/debug/max77705-typec/retry` (0200). Any write queues the
same work at once. Returns `ENODEV` unless host+sink, `EALREADY` at `altmode 7`. `dp_altmode` still applies.
The work now also returns at state 7, so a queued second run does not repeat discovery. No new opcodes or VDMs.
**`retry` also refuses when 7 is not a success:** state 7 is set after a failed DP Configure or no matching pin, and
can be left stale by the unplug race. Then only a replug helps.
A parameter set callback was not used: built-in parameters are parsed before the device exists.

## 3. Build and outputs
<build-host>: worktree `typec-boot` added there too, same diff (file sha256 `0bc529cf...253c` on both), script
`build/v103-extdisp-wd-typec-hs/build-wd.sh` (the `-wd-hs` one with new source and build dirs, tarball name, and the
command-line token in both the `scripts/config` line and the `wdcfg` check). The commit exists only on the laptop;
<build-host> has the change uncommitted.

- `out/boot-v103-extdisp-wd-typec-hs.img` `1d8e1e2b53056c32a26733faa9e646717b74bc7a804f185741f1d8396256d689`
- `out/modules-v103-extdisp-wd-typec.tar.xz` `3cff84e6fd1182dc14221bc220cb346f1057973567e6f7421b71e2d3af4b73b5`

| Check | Result |
|---|---|
| Build: `CONFIG_OK`, `WD_CONFIG_OK`, `KO_UNCHANGED`, `EMBED_OK`, `BUILD_OK`; lines matching `warning` | all present; 0 |
| `.config` and `.config.pass1` diff against `-wd-hs` | only `CONFIG_CMDLINE` |
| `System.map` has `max77705_typec_retry_write`, `_retry_fops`, `__param_dp_altmode` | pass |
| `strings Image`: command line ends `max77705_typec.dp_altmode=2` | pass |
| `unpack_bootimg` payload `cmp`, `avbtool verify_image` (as `boot.img`), size 67108864 | pass |
| Module tree identical to `modules-v103-extdisp-wd.tar.xz` (22 `.ko`); watchdog vermagic `7.3.0-p3s-rescue+` | pass |
| `sha256sum -c SHA256SUMS` after appending | pass |
| <build-host> `v103-extdisp`, `-wd-hs`, `v103-rescue`: nothing newer than the new build script; `src/wt-extdisp` clean | pass |

After the next laptop-to-<build-host> sync, the `git worktree repair` line in `plans/build-host.md` also needs
`../wt-typec-boot` (the plan was not edited).

Packing is artifact 11's: header v3, os 11.0.0 / 2026-01, same `--cmdline`, AVB hash footer, algorithm NONE.

## 4. Charge limit (`staging/power/`)

No kernel limit exists. `max77705_charger.c` lists `CONSTANT_CHARGE_VOLTAGE` as a property, but
`max77705_property_is_writeable()` returns true only for `CONSTANT_CHARGE_CURRENT` and `INPUT_CURRENT_LIMIT`, and no
`CHARGE_CONTROL_*` property exists. So the port writes the registers directly, as upstream does.

Checked against source: `CHG_REG_BASE 0xB0` + enum gives CNFG_04 `0xBB`, CNFG_06 `0xBD`; CV field bits 5:0, unlock bits
3:2 = 3; the mV/code table equals the driver's; charger is DT `charger@69`; fuel gauge supply is `max170xx_battery`.

Differences from upstream: writes refused unless config `I2C_BUS`/`I2C_ADDR` (empty by default) equal the sysfs
client of `max77705-charger` (driver name, compatible and 0x69 also checked); single `I2C_RDWR` transfers instead of
`I2C_SLAVE_FORCE` write-then-read; the raw register must match sysfs before any write; full voltage is
`voltage_max_design` (not a fixed 4400) and is the ceiling; `status` never opens `/dev/i2c-*`.

Checks: script run against a fake sysfs tree with I2C mocked (unset config, wrong bus, wrong address, over-voltage and
register mismatch all refused; 81 % wrote 4150 mV and unlocked; drain on at 83 %, off at 80 %, and `full` restore).
The real `transfer()` was run only against `/dev/null` (ENOTTY, so the structures marshal; `I2CMsg` is 16 bytes). The
`run` loop and a real I2C transaction were **not** exercised. `systemd-analyze verify` on the laptop only reported the not-yet-installed executable.

Risks: raw writes race the bound driver at register level (single transfers narrow this, they do not remove it);
the bus number is unverified; the 80 % / 4.15 V behaviour is upstream's measurement, not ours; python3 on the phone assumed.

## 5. On-phone steps for the lead (none run)

DP at boot:
1. Keep the current boot image for rollback. Flash `boot-v103-extdisp-wd-typec-hs.img` the usual way. Install the
   matching tarball (contents are the same as the `-wd` one; artifact 25 step 0 about the watchdog module still applies).
2. Boot with the monitor attached, then:
   ```
   cat /proc/cmdline; cat /sys/module/max77705_typec/parameters/dp_altmode   # ends ...dp_altmode=2 ; 2
   dmesg | grep -E 'altmode:|max77705'
   cat /sys/kernel/debug/max77705-typec/state                                # want altmode 7
   ```
3. If not 7: `echo 1 > /sys/kernel/debug/max77705-typec/retry; sleep 5`, then repeat the `dmesg` and `state` lines.
   If retry works where boot did not, the cause is timing; report the log line. An automatic bounded retry would be the next change.
4. `altmode 7` is also set when DP Configure fails: check dmesg for `DP Configure failed`. `retry` returns `EALREADY`
   there; replug instead.

Charge limit: follow `staging/power/README.md`; stop after `status` and check the bus before enabling.

## Open
- Existing, not fixed (artifact 13 N1): a work item running during unplug can leave `altmode_state` nonzero, so a replug
  may not rediscover. `retry` recovers it unless the stale value is 7.
- The command-line token is only in the <build-host> build script, not in a defconfig.
