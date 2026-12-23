# 43. USB-C controller latched in the moisture state (`typec-water`, merged5)

**Nothing here was run on the phone.** Compiled and packed only.

## Evidence (observed on the phone by the lead, before this work)
After thermal-protection shutdowns with a DisplayPort monitor attached: VBUS present, `CC_STATUS0` shows pin and Rp
current (`0x90`, `0xa0`, `0x60`) but `CC_STAT` 0 for every partner and both orientations; `CC_STATUS1` `0x0b`/`0x03`
instead of `0x09`/`0x01` (bit 1 set). Survived warm reboots. Writing `0x0F` to reg `0x80` at i2c-1 `0x25` fixed it at
once: the driver logged `USBC reset (sysmsg=05); re-initializing` and the port attached.

## Vendor source
https://github.com/exy2100/android_kernel_samsung_universal2100 , branch `lineage-23.2` at
`34237952ad8c476c274856c997f7c6e4e92a9946` (community copy, not the HZC2 binary).

Quoted:
- `max77705.h`: `BIT_ConnStat BIT(1)`; `DRY = 0x00, WATER = 0x01`. CC_INT bit 4 is `VCONNSC`, whose handler reads
  ConnStat (our `CC_INT_M` `0x20` masks only bit 5, so it is not masked).
- `max77705_reset_ic()`: `0x0F` to register `0x80`, `msleep(100)`, under the chip's i2c lock.
- Opcode `0x54`: data `0x03` / `0x02` ("Water Detect ON/OFF") is sent **only** from the sysfs `CTRL_OPTION` write
  (`max77705_control_option_command()` cmd 3 / 4). In the two files read (`max77705_usbc.c`,
  `max77705_cc.c`) nothing sends it with these values at init; the function has no factory `#ifdef`.
- The same opcode is `OPCODE_SAMSUNG_FACTORY_TEST`, used for auto VBUS: init sends data `0x00` ("TURN OFF THE AUTO
  VBUS"), which our `fw_init` already did; data `0x02` is "TURN ON THE AUTO VBUS" (its callers are commented out).
  So **`0x02` has two labels in the vendor code**.
- `max77705_usbc_shutdown()`: in WATER state, resets only if `CONFIG_UPGRADED_WATER_DETECT`, VBADC 0 and not hiccup
  mode. Otherwise, with RID and UID open and ship mode off, resets, masks all four interrupt registers (`0xFF`) and
  reads `UIC_INT`. In that branch, if DP is connected, it also drives `dp,aux_sw_oe` high right after the reset.
- `arch/arm64/configs/samsung/exynos2100.config:946`: `# CONFIG_UPGRADED_WATER_DETECT is not set`.

**Mismatch with the task brief:** in that stock config the vendor does **not** reset in the WATER state at shutdown.
This driver does (without VBUS, as the brief asked); the probe-time reset would do the same on the next boot.

Vendor resets happen at shutdown and on a `SYSMSG_BOOT_POR`. **The automatic runtime reset is our choice**; only
the mechanism is taken from the vendor. The vendor reset-on-POR was not copied (it could loop with ours).

## Change
Branch `typec-water` from `idle-pmu`, worktree `src/wt-water` (laptop and build host), commit `07f5db54a`.
One file, `drivers/usb/typec/max77705_typec.c`.

- ConnStat is tracked; one `dev_warn` per transition; `state` shows `water 0|1` and `water_resets N`.
- While water and `CC_STAT` = no connection: a delayed work resets after 2 s, re-checking first. At most once per
  60 s and 3 times per boot; if the state persists, the next attempt is queued. Checked at probe after the IRQ is
  requested.
- The reset runs with the IRQ disabled and the driver lock held (as `srccap`/`pd_request`), so never from the IRQ
  thread. It drops our partner/role/VBUS first, resets, waits 100 ms, then runs the existing re-init path itself
  (the mailbox reads would otherwise consume the clear-on-read SYSMSG flag); if no reset message is there, it
  re-initializes anyway.
- `max77705_typec.water_reset` (default Y, writable). Debugfs `reset` (write-only): one reset whatever the state, not
  counted.
- `max77705_typec.water_detect` (default `-1`: nothing sent). `0` sends `0x54 0x02`, `1` sends `0x54 0x03`, at each
  controller init (to apply at run time: write it, then `reset`). **Both values overlap the auto VBUS byte**
  (`0x03` contains `0x02`); `0` may enable the firmware's own VBUS switching and gives up water protection. The
  vendor expects no reply (`read_length` 0), so a "water detect failed" warning may be a false alarm. Untested; do
  not use without reason.
- `.shutdown`: interrupt off, work stopped. Water: reset only without VBUS (and `water_reset=Y`). Else DP alt mode or
  host role: VBUS boost off, reset, mask interrupts, read `UIC_INT`. Other states untouched (stock would reset those
  too). Vendor's RID/UID and ship-mode conditions are not checked (we track none of them).
- New struct fields are at the end, so `p3s_dp`'s copy of the layout holds.

## Outputs
| File | sha256 |
|---|---|
| `out/boot-v103-merged5-hs.img` | `c4e50aa5affe57ae84b314754096c648f2fe20b988f9aa63e6630d6de1b21f78` |
| `out/modules-v103-merged5.tar.xz` (22 modules) | `5b2ea8931e2174787cf723d153598ad9321b7f4948b9e3557a2eba213b142086` |
| `out/extmods-merged5/p3s_dp.ko` (not in SHA256SUMS) | `c24fb74779575fd0a6951fed14d51a387d1b648ba86b650d17e9983f8dea4c67` |
| `out/extmods-merged5/p3s_dpkms.ko` (not in SHA256SUMS) | `1c026e909ffb75a70cfa147b71a14349496c533cd0bee07dc2d1896c05d66fc5` |

Display modules were built from copies in `dp-merged5/` of the `dp-merged4/` sources; byte-identical to merged4's.

Build: `build/v103-merged5-hs/build-merged.sh -hs exynos2100-p3s-hs` (merged4 script, only source dir and names
changed). `BUILD_OK`, `EMBED_OK`, `KO_UNCHANGED`, 0 `warning` lines (kernel; display modules with `W=1`), config
identical to merged4, `checkpatch.pl` clean. The driver was not built with `W=1` or sparse. `avbtool verify_image`
pass (as `boot.img`), `unpack_bootimg` payloads `cmp` equal, size 67108864, module file list same as merged4 (compared on the first build; the final one, after a parameter
description edit, has 22 modules),
`sha256sum -c SHA256SUMS` all OK. After that rebuild, the two merged5 lines this task had appended to `SHA256SUMS`
were replaced; older lines untouched.

## Inferred, not proven
- That `CC_STATUS1` bit 1 is what blocks the connection: fits the vendor define and the one manual recovery.
- That the reset clears the latch every time (seen once), and that 100 ms is enough before the re-init commands.
- Why the latch happens (SBU is AUX in DP mode; a hard power-off may leave it low). A kernel critical thermal trip goes
  through `hw_protection_trigger()` to a normal or `kernel_power_off()` shutdown (`kernel/reboot.c`), so the
  **untested shutdown reset runs in the scenario that triggered the bug**. A hardware power cut or emergency
  restart skips it.
- **AUX switch not mirrored:** the vendor turns it off (`aux_sw_oe` high) after the shutdown reset. That GPIO belongs
  to the out-of-tree `p3s_dp` (`aux_oe`), which this change does not touch. Since SBU low flags water, our shutdown
  reset with a monitor attached could itself produce the latch.
- **No off switch at boot:** the driver is built in and `CMDLINE_FORCE=y`, so `water_reset=N` cannot be set before
  the probe-time check. To avoid the automatic reset at boot, roll back to merged4 (or rebuild).
- After a reset the status may read dry for a moment and report water again later; the limits cover that.
- The vendor blocks all i2c traffic to the chip during the reset; we only hold this driver's lock. `p3s_dp` or
  another client of `0x25` could see errors for 100 ms.
- With real moisture the reset briefly re-enables the CC logic (up to 3 times per boot). On a wet port set
  `water_reset=N`.
- Effect of the shutdown reset on reboot, charging in the bootloader, and `water_detect` values: never executed.

## On-phone test (lead)
0. Rollback pair: `out/boot-v103-merged4-hs.img`, `out/modules-v103-merged4.tar.xz`, `out/extmods-merged4/`. Install as
   artifact 36 describes, with the merged5 files. The idle notes of artifact 42 still apply.
1. `S=/sys/kernel/debug/max77705-typec; cat $S/state` (expect `water 0`, `water_resets 0`);
   `grep . /sys/module/max77705_typec/parameters/water_*` (`-1`, `Y`); no `moisture` line in `dmesg`.
2. Manual reset, **with the port unplugged**, on a console that does not need USB: `echo 1 > $S/reset`. Expect
   `manual controller reset` and `USBC reset (sysmsg=05); re-initializing`. If `USBC reset (sysmsg=05)` is missing, the fallback init ran: report that. Plug a charger, then a monitor: both must
   attach as before. No `Unbalanced enable for IRQ` or i2c errors.
3. Repeat `echo 1 > $S/reset` with a charger attached, then with the monitor: detach, reattach, `altmode 7` again.
4. `cat $S/srccap` and a `pd_request` still work afterwards.
5. Reboot with the monitor attached, and with a USB stick: clean reboot, attach works after boot. `poweroff` with the
   monitor attached, then power on. After **each** such boot record `grep water $S/state` and `dmesg | grep moisture`
   (expect `water 0`, `water_resets 0`; a count of 1 suggests the shutdown reset latched it).
6. If the latch recurs: record `dmesg | grep -E 'moisture|USBC reset'` and `cat $S/state`. Expect the automatic reset
   within a few seconds of boot or detection, then an attach. Do not try to provoke it with liquid.
