# 81. Suspend: dwc3 resume hard lockup and UFS hibern8 exit failure

2026-12-23. Phone not contacted. Labels: **V** verified (log or source), **I** inferred, **A** assumed.
Log line numbers are of `dp/results/suspend-pmtest-crash-2026-12-23.txt`. **Neither fix has run on the phone.**

Branch `suspend-fix` from `689dd2807`, worktree `src/wt-suspendfix` (laptop and <build-host>, same hashes).
Patches in `patches/suspend-fix/`.

| Commit | Change |
|---|---|
| `cde0ed60b` | DT: `samsung,always-on` on `pd_hsi0` |
| `0cdc504b2` | `ufs-exynos`: `rpm_lvl` and `spm_lvl` = 5 on Exynos 2100 |

## 1. dwc3 resume hard lockup

**Cause (chain V up to "never switched on"; that this causes the lockup is I): the HSI0 power domain (dwc3, USB PHY, CMU_HSI0) is switched off in `suspend_noirq` and never switched on again.**

The DT binds `snps,dwc3` directly, so `dwc3-exynos.c` is not in the path (**V**). Local changes since the omnipha base
`4e96a5b7b` in usb/phy/ufs: none in `drivers/usb/dwc3` or `drivers/ufs`; 21 lines in `phy-exynos5-usbdrd.c`
(`df4941022`, `pipe3_ready`) and the `max77705_typec.c` commits; none adds system PM ops (**V** `git diff --stat`).

- **V** Line 646: `Power domain power-domain@15862480 disable failed (status=0x1)`, inside the 200 ms
  `genpd_suspend_noirq` of `15862000.power-domain` (645-647). That device is the last member of `pd_hsi0` to suspend.
- **V** `genpd_sync_power_off()` wrote "off" (`exynos-pm-domains.c`, `__exynos_pd_power_locked`), the status poll timed
  out, and genpd returned before `status = GENPD_STATE_OFF` (`drivers/pmdomain/core.c:1431-1445`). The PMU request stays 0.
- **V** `genpd_sync_power_on()` returns early for a domain still marked on (`core.c:1475`). Resume of 15862000 takes
  0 usecs (741-742): nothing writes "on".
- **V** The PHY driver's `pm_runtime_forbid()` (`phy-exynos5-usbdrd.c:3142`) is meant to hold this domain because HSI0
  has no save/off sequence; it does not stop system-sleep power-off.
- **V** `devices` level has no noirq phase: the same `dwc3_plat_resume` returned there after 122 ms (144-145).
  At `platform` it starts at line 1083 and never returns.
- **I** The PMU completes (or half-completes) the pending power-off during the 5 s wait, and the first access in
  `dwc3_pm_resume` stalls the bus. The first candidate is `dwc3_clk_enable()` -> `bus_clk`, a CMU_HSI0 gate
  (`clk-exynos2100.c:623`) written under `spin_lock_irqsave` (`clk-gate.c`): IRQs off, and CPU 4 does not even answer
  the NMI. The dwc3 soft-reset poll is bounded (`core.c:349`), so a stalled access is more likely than a software spin.
  The exact instruction is **not proven** (no CPU 4 backtrace).

**Fix:** `samsung,always-on;` on `pd_hsi0`; genpd then skips it (`core.c:1409`). Cost: HSI0 stays powered in suspend
(it already never turns off at runtime). The power cost in s2idle is not measured.
**Needs a new kernel image** (built-in DTB). There is no runtime knob to test it on merged7a.

## 2. UFS hibern8 exit failure

**Cause (I; the code facts below are V): the suspend hook holds the UFS device in reset while the core leaves the link in hibern8.**

omnipha saw the same `hibern8 exit failed 5` on an abort inside `dpm_suspend()` (artifact 71), so it does not depend on
suspend depth. Line numbers below are of `689dd2807`.

- **V** `gs101_ufs_suspend()` (`ufs-exynos.c:1833`, also used by 2100) writes `HCI_GPIO_OUT = 0`, the bit
  `exynos_ufs_dev_hw_reset()` (`:1664`) pulses. `exynos_ufs_resume()` (`:1856`) never releases it.
- **V** Default level is 3: device sleep, link hibern8 (`ufshcd.c:11214-11219`). State at failure: power mode 2, link 2,
  `hibern8_exit_cnt=0` (182, 186). `pwr ctrl cmd 0x18 ... upmcrs:0x5` (178), then `ret = 5` (216-217).
- **I** A device in reset cannot answer `DME_HIBERNATE_EXIT`.
- **V** The system recovered by a full link startup inside the same resume (218-224, 674 ms). Four of its `dme-set ... failed 0
  retries` lines also appear at a normal boot (`merged7a-boot1-dmesg` 385-388). One does not: line 218, `0x4021`
  (`T_PEERDEVICEID`, set at `ufs-exynos.c:869`). I/O continued; watch it, since this path is now the normal resume.
- **V** `suspend-pmtest-log-2026-12-23.txt`: freezer and devices `rc=0`, all `failed_*` 0, success 1 then 2 (so the
  kernel does not count the UFS failure); it ends at `--- pm_test platform`.

**Fix:** level 5 (device powerdown, link off) for both runtime and system PM. Resume then goes through
reset-and-restore, and `hce_enable_notify` releases the reset (`ufs-exynos.c:1753`). This also avoids relying on the PHY
keeping its setup under isolation. `rpm_lvl` is inert by default (`caps=0x180` = WB_EN | CRYPTO, no
`UFSHCD_CAP_RPM_AUTOSUSPEND`); it is set because the same hook would run if runtime PM were enabled by hand.

**Cost:** a cold link startup on every resume of the root device. In today's log the restore itself took about 0.26 s
(217-224); the rest of the 674 ms was the failed exit and the state dump. VCC was already switched off at level 3;
level 5 adds device powerdown and link off.

**Not chosen:** keeping hibern8 and not asserting reset. It would resume faster, but whether the M-PHY keeps its setup
under PMU isolation (`samsung_ufs_phy_power_off`, no recalibration on power-on) is untested here. It can be tried later.

**Needs a new kernel image**: `ufs-exynos.ko` is in the initramfs embedded in `Image` (`build-merged.sh`).
It can be tried on merged7a without flashing:
```
for k in spm_lvl rpm_lvl; do echo 5 > /sys/bus/platform/devices/13100000.ufs/$k; cat /sys/bus/platform/devices/13100000.ufs/$k; done
```

## Compile checks (<build-host>)

```
T=$HOME/s21Ultra; O=$T/build/suspendfix; cp $T/build/v103-merged7a-hs/.config $O/.config
M="make -C $T/src/wt-suspendfix O=$O ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-"
$M olddefconfig; $M -j16 modules_prepare
$M -j16 W=1 drivers/ufs/host/ufs-exynos.o                      # no warnings
$M W=1 exynos/exynos2100-p3s.dtb exynos/exynos2100-p3s-hs.dtb  # rc 0, 4 warnings (baseline of artifact 73: 4)
```
`fdtget` finds `samsung,always-on` on `/soc@0/power-domain@15862480` in both DTBs.
`checkpatch`: per patch, missing `Signed-off-by` and the `Co-Authored-By` form only (as the rest of the branch).
No full `Image`, modules or boot image was built.

## Next phone run

1. merged7a, set the two UFS levels to 5 (above), `pm_test=devices`. Expect no `hibern8 exit failed`; check I/O.
   Do not run `platform` on merged7a.
2. New image: `devices`, then `platform`. Pass: no `disable failed` line (success prints nothing). With debugfs, check
   `/sys/kernel/debug/pm_genpd/pm_genpd_summary` and `.../power-domain@15862480/idle_states` (rejected count 0).
3. If `platform` still hangs: before the run, `cd /sys/kernel/tracing; echo 'dwc3_* exynos5_usbdrd_* clk_gate_*' >
   set_ftrace_filter; echo 16 > buffer_size_kb; echo function > current_tracer;
   echo 1 > /proc/sys/kernel/ftrace_dump_on_oops`. The console buffer is only 64 KiB (**A** that the tail is enough);
   keep the pstore dmesg and console.

Leftovers on <build-host>: `build/suspendfix`, `/tmp/suspendfix.bundle`, worktree `src/wt-suspendfix`.

## Seen, not changed

- `pd_dpub`, `pd_dpuf0`, `pd_dpuf1` are also powered off and on in noirq (632-643, 743-754) without error. No driver
  restores DECON/DSIM state, so the display may stay frozen or dark after resume. **I** Likely the next failure.
- `max77705_poll_work` does I2C while the adapter is suspended (WARN, 671-704); the work should be freezable.
- `exynos-pm-domains.c` does not undo a timed-out power-off (writes 0, returns, genpd believes "on"). Any other domain
  that fails this way will break the same way. A rollback write was not added (untested on this PMU).
- The UFS recovery printed a failure on resume but the system continued; the `platform` run crashed before UFS resume,
  so the noirq path for UFS has not been seen at all.
