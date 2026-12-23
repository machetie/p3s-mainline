# 13 - Review of `extdisp` (4e96a5b7b..83fb31ede)

Static review only: nothing built, booted or connected to a phone. Paths are in `src/wt-extdisp`.
Verdict: **reject** (one blocker, small DTS fix).

## Blocker

### B1. GPU sensor is effectively unmonitored: no polling, no critical trip
- `arch/arm64/boot/dts/exynos/exynos2100-p3s.dts:850` (`g3d-thermal` deletion at :806), `gpu-thermal` (`polling-delay = <0>`, sensor 3); decompiled DTB agrees (`polling-delay = <0x00>`, trips 85/95 passive, 115 hot).
- `drivers/thermal/samsung/exynos_acpm_tmu.c` provides only `get_temp` (no IRQ, no `set_trips`). `drivers/thermal/thermal_core.c:289-295` arms a timer only if the zone is already passive or `polling_delay` is non-zero. So the zone is read at registration and cooling-device binding (and resume), then never again. Unless the GPU is already above 85 C at one of those moments, the cooling maps never fire.
- `83fb31ede` removes `g3d-thermal` (the only polled zone on sensor 3, 5 s) and applies its "polling 0 is broken" reasoning to the CPU zones only. Its premise that keeping `gpu-thermal` keeps GPU cooling is not true.
- No GPU zone has a `critical` trip, so nothing powers the phone off for GPU overheat.
- Inherited from v103 (same `gpu-thermal` there); `g3d-thermal` from 0002 only had a `hot` (notify-only) trip. So not a loss versus v103, but it should not be flashed for a display workload like this.
- Fix now: in `gpu-thermal` set `polling-delay = <1000>` (keep passive 250). A misread only throttles the GPU.
- Fix after first boot: add `trip-critical` (110000, hysteresis 0) only once logs show sane sensor-3 values. 0002 itself says this block "may be unpowered and read oddly" (`exynos2100.dtsi`, above `g3d-thermal`); a critical trip on a bad reading would power off at every boot. This half stays open until then.

## Should-fix

### S1. `pipe3_ready` is never cleared (0001, upstream code): possible SError on plug
- `drivers/phy/samsung/phy-exynos5-usbdrd.c:1727` sets it; `exynos5_usbdrd_gs101_phy_exit` (:1755) isolates the PMA (PMU 0x730) but leaves it true. `orien_sw_set` (:1931) then runs `pipe3_init`, which touches PMA registers. The driver's own comment in `gs101_phy_init` says PMA access while isolated gives an SError (panic).
- Reachable when an orientation change arrives after dwc3 has exited its PHYs: system suspend in device role (`dwc3_suspend_common` -> `dwc3_core_exit`), dwc3 unbind, or a dwc3 probe unwind.
- This is the only new crash path found, and S2 feeds it: a failed dwc3 core init calls `dwc3_phy_exit` (`drivers/usb/dwc3/core.c`), leaving `pipe3_ready` true with the PMA isolated, so the next plug can hit the SError and `panic=10` reboots.
- Fix: in `gs101_phy_exit`, for the PIPE3 instance, set `phy_drd->pipe3_ready = false` under `phy_mutex` before isolating.

### S2. SuperSpeed puts the rescue gadget (ttyGS0 / SSH over USB) behind an untried PMA
- `dr_mode`, `role-switch-default-mode = "peripheral"` and role-switch wiring are unchanged; PHY init order is usb2 then usb3 (`dwc3_phy_init`).
- New: `phys` adds `usb3-phy`, so the PMA is un-isolated and the link clock is switched to PMA pclk (`ctrl_pma_ready`: `CLKRST_LINK_PCLK_SEL`, `FORCE_PIPE_EN` cleared). v103 left the PMA in low power behind the pipe override.
- `&usbdrd_phy` (p3s.dts:532) gives no `pll-`, `vdda-usbdp-` or `vddh-usbdp-supply`; these become dummy regulators, so the rails depend on what the bootloader left on.
- A PLL lock timeout is logged but ignored (`pipe3_init` returns void). If PMA pclk is then absent, `dwc3_core_soft_reset` can time out and no UDC appears, high speed included. Not shown to happen; unboundsrv's patch is presumably run on this model, but not verified on this tree.
- Also: every plug now re-resets the PMA (orientation goes NONE -> NORMAL/REVERSE), possibly under a bound gadget.
- Fix: keep a second DTB without the three `usb_dwc3` lines (HS only) as fallback, or make SuperSpeed the second boot step. Have pstore or Wi-Fi as a console that does not depend on USB.

### S3. cpufreq is built in with no boot-time opt-out
- `drivers/cpufreq/exynos2100-acpm-cpufreq.c:202-222` (tables :46), `build/v103-extdisp/.config:614`: registers on any exynos2100, schedutil default, up to 2.21/2.08 GHz; `=y` with `CMDLINE_FORCE`; it does not depend on the thermal driver having probed. `set_rate` is fire-and-forget (firmware status ignored, `cur_khz` assumed).
- `83fb31ede` also deletes omnipha's note that the DVFS IDs (2/3/4) are unverified; nothing in tree verifies them.
- Fix: `CONFIG_ARM_EXYNOS2100_ACPM_CPUFREQ=m` for first boot, load by hand after checking that the thermal zones read.

### S4. ISP/NPU/CP zones are a new, untested firmware interaction
- `arch/arm64/boot/dts/exynos/exynos2100.dtsi:1670,1684,1698`; `drivers/thermal/samsung/exynos_acpm_tmu.c:50` `get_temp` sends `tz_control(enable)` on first read. unboundsrv's driver did not send it by default; v103 did not register these zones. They carry only `hot` trips, so they protect nothing.
- Fix: in the p3s `thermal-zones` node add `/delete-node/ isp-thermal;`, `/delete-node/ npu-thermal;` and `/delete-node/ cp-thermal;` for first boot.

## Question 3: cpufreq clocks and OPPs
0002 adds no CPU OPP tables, `clocks` or cpufreq DT nodes. The driver hardcodes its frequency tables and registers its own platform device; it finds ACPM by `samsung,exynos2100-acpm-ipc`, which exists. `gpu_opp_table` is untouched. ACPM IDs 2/3/4 on channel 0 cannot be verified from this tree.

## Notes
- N1. **0001** +/- lines are identical to the patch. 0001 code (`drivers/usb/typec/max77705_typec.c:262-327`): `altmode_work` can overwrite `altmode_state` after unplug (`cancel` only on remove); state 7 is set even if Configure failed or no pin matched; `pins` ORs both VDO pin fields; no Exit Mode.
- N2. **DP scope** confirmed: Discover Identity/SVIDs/Modes, Enter Mode, DP Status (reply unused), DP Configure (pin D preferred, else C), only as data host + power sink. No `typec_register_altmode`, no mux state, no HPD/hotplug, no DP signal; `VDM_INT_M = 0xff` (`max77705_typec.c:344`). It does not run when connected to a PC as a device.
- N3. **0002** differs only by the dropped thermal hunks: `Kconfig` symbol, `Makefile` line, `exynos-acpm-thermal.c`. Dropping is correct. In-tree `exynos_acpm_tmu.c`: same compatible, `#thermal-sensor-cells = <1>`, ids 0..6, channel 9 (DT and default), handle from parent node. DTB `thermal-sensor` node differs only in property order and phandle. Differences: in-tree always sends tz_control, registers a zone even if its first read fails, adds hwmon. Neither programs trips. Repeated read errors end in `thermal_zone_broken_disable`.
- N4. **0003** +/- differences are file order only. `CONFIG_WATCHDOG` is off, so its C hunks were never compiled and the DT node is inert.
- N5. **0002/83fb31ede** (`exynos2100.dtsi:1551` onward) CPU zones: sensors 0/1/2, passive 70 -> cpu7 / cpu4-6 / cpu0-3, hot 95, critical 110, polling 1000/50 ms. No duplicate sensor. Board `*-hot` 115 C trips are dead (above critical). `THERMAL_EMERGENCY_POWEROFF_DELAY_MS=0` means no forced-off timer if userspace poweroff hangs; consider a non-zero delay. If TMU probe fails, CPUs scale with no protection (see S3).
- N6. **0004 / RTC**: in-tree `rtc-s2mps23-acpm.c` covers read/set time, and the node exists under `&main_pmic`. It differs: no CAPSEL restore or "time invalid" warning after RTC reset, and it clears WTSR/SMPL on power-off, which 0004 deliberately leaves alone. Unchanged from v103; the branch touches no RTC file.
- N7. **Config delta** v103 -> extdisp: `ARM_EXYNOS2100_ACPM_CPUFREQ`, `CPU_FREQ` (+ `GOV_SCHEDUTIL` default, `GOV_PERFORMANCE`, `GOV_ATTR_SET`), `CPU_THERMAL`, `CPU_FREQ_THERMAL`, `SCHED_HW_PRESSURE`, `TYPEC_DP_ALTMODE`, `DRM_AUX_HPD_BRIDGE`, `AUXILIARY_BUS`, `BLK_DEV_LOOP` (min 8), `HID_MULTITOUCH` all `=y`; `DRM_UDL=m`; `ENERGY_MODEL`, `UCLAMP_TASK` stay off. Only the cpufreq/thermal ones change boot behaviour.

## Not checked
- DVFS IDs 2/3/4 and channel 0, sensor-to-block mapping: no vendor source consulted.
- Whether the USBDP rails are on at boot; anything on hardware.
- unboundsrv upstream repo not re-fetched (saved patch hashes match the worker's report and `SOURCE`).
- Build log and artefact hashes not re-verified; no rebuild.
