# 92. Idle power on p3s: what the vendor kernel does, and what to try

2026-12-23. Source reading only. The phone and the build host were not contacted. **No experiment here has been run.**

Labels: **[V]** verified in source, **[I]** inferred, **[A]** assumed.

Sources:
- `FK:` = `github.com/FlopKernel-Series/flop_exynos2100_kernel` at `dc17ad08a8b4f7fcabd3f949d9c83ff11c5f80ee` (vendor 5.4 code, community edited).
- `SDT:n` = line n of the decompiled stock DTB from `stock/HZC2-XSA/vendor_boot.img` (stock numbers, not Flop's).
- `ours:` = `src/wt-merged9/`. Built config read from `out/Image-v103-merged9-hs`: `CPU_IDLE=y`, `NO_HZ_IDLE=y`, menu governor, no `ENERGY_MODEL`, `PCIEASPM_DEFAULT`, `CFG80211_DEFAULT_PS=y` [V].

Baseline (measured by the owner): 0.49 A at 3.75 V, about 1.84 W.

## 0. Ranking (expected saving per unit of risk)

| Rank | Step | Saving | Risk |
|---|---|---|---|
| 1 | Keep Wi-Fi power save on; hold MIF at 1716 MHz | 0.04 A + 0.065 A (measured separately; sum not measured) | low / medium, both already run |
| 2 | CPU: confirm `c2` is armed; test a little-cluster cap; find the wakeups | unknown, possibly large | low |
| 3 | Read every power-domain status | unknown | very low (read only) |
| 4 | MIF 1352 (fix the read-back first) | maybe 0.02-0.03 A over 1716 [A] | medium (hang) |
| 5 | INT devfreq (400/267 instead of the boot level) | unknown | medium (hang) |
| 6 | PCIe ASPM L1, then L1.2 | unknown | medium-high (loses the only link) |
| 7 | USB controller runtime suspend | unknown, probably small [A] | low-medium |
| 8 | UFS clock gating + hibern8 | unknown | high (root file system) |
| 9 | Cluster off, then SICD | unknown, probably large over time [A] | high (hang), large work |

## Rules for every experiment
- A = 60 s of current readings before, B = during, A again after the revert. Same Wi-Fi traffic.
- Revert with a timer that does not need SSH: `systemd-run --on-active=300 sh -c '<revert>'`.
- `sync` first; no package installs or large writes. A timer does **not** run on a hung kernel: check that the watchdog is armed (`wdctl`). A watchdog reset protects availability, not data in flight; with a journaling root the residual risk is small, not zero [A].

## 1. MIF (memory clock)

### Levels
The vendor PLL tables list 13 levels; main and sub PLL tables are identical [V] `FK:drivers/soc/samsung/cal-if/exynos2100/cmucal-node.c:179-209`. PLL rate = 2 x MIF.

| MIF kHz | M/P/S | | MIF kHz | M/P/S |
|---|---|---|---|---|
| 3172000 | 366/3/0 | | 1352000 | 312/3/1 |
| 2730000 | 315/3/0 | | 1014000 | 234/3/1 |
| 2535000 | 390/4/0 | | 845000 | 195/3/1 |
| 2288000 | 264/3/0 | | 676000 | 156/3/1 |
| 2028000 | 234/3/0 | | 546000 | 252/3/2 |
| 1716000 | 198/3/0 | | 421000 | 259/4/2 |
| 1539000 | 592/5/1 | | | |

- Mux `CMU_MIF 0x600` bits [5:4]: 0 oscillator, 1 switch clock, 2 main PLL, 3 sub PLL [V] `cmucal-node.c:1429-1434`, `:1884`. PLL_CON3 main `0x10c`, sub `0x14c` [V] `cmucal-sfr.c:94,96`.
- Which PLL holds which level is **not** fixed in source: the APM firmware chooses, probably alternating [I].
- Accepted levels: the firmware takes them from ECT (`0x90000000`, 0x3a000), which has not been dumped. Stock DT references min 421000, max 3172000 (`SDT:19326`) and GPU tables use 546, 676, 1014, 1352, 1539, 1716, 2028 (`SDT:3443-3445`). That firmware accepts exactly the 13 rows is [I].
- Voltage boundaries (PLL kHz): 4266000 / 3732000 / 2704000 / 1420000 / 710000, so 1352 MIF is the top of one voltage step [V] `cmucal-vclk.c:4273-4278`; that this is where the next saving appears is [I].

### Why the read-back returned 0 at 1352
Our decode returns 0 if the mux is not 2 or 3, or if M/P/S is not in its table [V] `patches/mif-devfreq/0001-*.patch` `mif_hw_khz()`. The table already contains 312/3/1 = 1352000 and the formula agrees [V]. So one of these is true: mux read 0/1; the firmware's (ECT) dividers differ from the source table; or the read happened mid-switch (20 ms wait) [I]. Vendor source cannot decide it. Do not change the decode before reading the raw registers.

### Who asks for what (vendor)
| User | MIF | INT | Source |
|---|---|---|---|
| Panel 1440x3200 at 60 Hz | no floor from this path | 200000 | `FK:drivers/video/fbdev/exynos/dpu30/bts.c:36-38` (high case needs fps >= 63) and `dpu_bts_set_bus_qos` [V] |
| Panel 1440x3200 at 120 Hz | 546000 | 400000 | same [V] |
| DisplayPort on | 1352000 (1794000 from 500 MHz pixel clock) | 534000 at >= 500 MHz | `bts.c:988-1015` [V] |
| Panel hibernated | dropped | 0 | `bts.c:1078-1100` [V] |
| UFS | none (no `perf-mif` node in stock DT [I]) | 267000 while clocks on | `SDT:14392` `freq-int`; `FK:drivers/scsi/ufs/ufs-exynos.c:1570-1586` [V] |
| PCIe | none seen | 267000 | `SDT:14289` [V] |
| Wi-Fi (bcmdhd) | 400000 on request (trigger not checked) | - | `FK:drivers/net/wireless/broadcom/bcmdhd_101_16/dhd_linux.c:6720` [V] |
| GPU graphics 130 / 221 / 312 MHz | 676000 / 1014000 / 1539000; none when off | - | `SDT:3443` [V], column meaning [I] |

Bandwidth-based requests from the BTS core (`bts_update_bw`) were not analysed.

### Steps
1. Now, no code: `target_khz=1716000` with `exynos2100-acpm-mif` (saves 0.065 A measured). Keep DP at >= 2028000 for 4K60; set `enable=0` before suspend (artifact 62).
2. **Experiment M1** (raw read at 1352; reboot first to clear the latch):
   ```
   sync; insmod p3s_clkpeek.ko; insmod exynos2100-acpm-mif.ko verify=N
   P=/sys/module/exynos2100_acpm_mif/parameters; D=/sys/kernel/debug/p3s_clkpeek
   systemd-run --on-active=60 sh -c "echo 0 > $P/enable"
   echo 1352000 > $P/target_khz; echo 1 > $P/enable; sleep 2
   cat $D/mif_mux $D/mif_pll_main $D/mif_pll_sub; sleep 5; cat $D/mif_mux
   ```
   `verify=N` removes the driver's own fallback, so the timer is the revert. `acpm-cpufreq` must already be loaded. The CPU floor (2288000 while mid/prime run fast) still applies; cap `policy4/7` as in artifact 62 step 5 if the request does not go down.
3. Fix the decode from those values (accept what is read; add the ECT dividers or the switch-clock case). Then measure current at 1352.
4. Below 1352 needs the module's hard floor lifted. Only with DP unplugged and the panel asleep; 546 is the vendor's 120 Hz floor. Saving unknown.

Risk: hang or memory corruption on a bad switch (artifact 62 section 5).

## 2. INT (internal bus)

- ACPM DVFS id 1 (`dfs_id 0xb040001`), channel 1 in the vendor DT, `use_acpm` [V] `SDT:19366-19385`, `FK:.../exynos2100/acpm_dvfs_exynos2100.h`. Ours sends DVFS requests on channel 0 and they work for CPU and MIF (artifact 62).
- Stock: initial = max = 800000, min = suspend = 80000, reboot 400000 [V] `SDT:19375`. So nothing lowers it on our kernel [I]; the live value has not been read.
- Level list: from ECT, not available. Values the vendor requests: 80000, 200000, 267000, 332000, 400000, 533000/534000, 800000 [V] (tables above; `SDT:18936`).
- Idle floor in vendor terms: display 200000 (60 Hz) or 400000 (120 Hz); UFS and PCIe 267000; USB `usb-pm-qos-int` is absent from the stock DT, so 0 [I] `FK:drivers/usb/dwc3/otg.c:1254-1260`.
- Voltage rail: **not found**. The APM firmware is assumed to move it with the frequency [A].
- Same request shape as MIF (`{id, kHz, FREQ_REQ}`) is enough to send [V]. Whether INT also needs `SET_INIT_FREQ` (the vendor sends it at probe) is unknown [A]. No single register verifies INT; `FREQ_GET` may return the boot value.

Steps:
1. **I1** (read only): `insmod p3s_clkpeek.ko; cat /sys/kernel/debug/p3s_clkpeek/acpm_int`.
2. Generalise the MIF module to id 1 (parameter for id and level list, no register verify).
3. **I2**: request 400000 with a 120 s revert to 800000; check `dmesg`, checksum a RAM file, measure. Then 267000. Do not go below 267000 with UFS and PCIe active.

Saving unknown. Risk: bus underflow or hang.

## 3. UFS

Vendor:
- Caps are only `CLK_GATING | HIBERN8_WITH_CLK_GATING` [V] `FK:drivers/scsi/ufs/ufs-exynos.c:495-499`. So idle power comes from **software** hibern8 plus clock gating, gate delay 150 ms [V] `FK:drivers/scsi/ufs/ufshcd.c:1917`.
- `spm_lvl = 5` [V] `ufs-exynos.c:1634`. `rpm_lvl` left at the core default; runtime autosuspend capability not set [V].
- Core would set AHIT 150 ms if the controller advertised auto-hibern8 [V] `ufshcd.c:9597-9599`. No `BROKEN_AUTO_HIBERN8` match in the vendor variant [V grep].
- While gated it also drops the INT request and marks itself idle for SICD [V] `ufs-exynos.c:1558-1595`.

Ours:
- `exynos2100_ufs_drv_init` passes `clk_gating=false` and sets `rpm_lvl = spm_lvl = 5` [V] `ours:drivers/ufs/host/ufs-exynos.c:236-275`. The comment says gating would disable `core_clk` before `HCI_CLKSTOP_CTRL`.
- No `BROKEN_AUTO_HIBERN8` quirk for 2100 [V] `:2416-2428`. `auto_hibern8` returns an error only if the capability bit or quirk says unsupported [V] `ours:include/ufs/ufshcd.h:1419-1423`. So the controller most likely does not advertise auto-hibern8 [I]: **AHIT is probably not an option; gating is.**

To allow gating: pass `true` (better: a module parameter, default off), and first prove the order "hibern8 enter, internal clock stop, then CCF gate" against vendor `setup_clocks` / `hibern8_notify`. gs101 in our file already uses gating [V] `:255-258`, which is not proof for 2100. The driver is in the initramfs, so this needs a new image; there is no live switch (the sysfs `clkgate_*` files exist only with the capability).

The resume failure (artifacts 71/81) was attributed to the suspend hook holding the device in reset [I, artifact 81]. Gating does not call that hook, but it does exercise hibern8 exit thousands of times on the root device, which has not been proven here.

**U1** (read only): `busybox devmem 0x13100000 32` (host capabilities; bit 23 = auto-hibern8), `cat /sys/bus/platform/devices/13100000.ufs/{rpm_lvl,spm_lvl,power/runtime_status}`. Do not try runtime suspend on the live root disk. First gating test: rescue initramfs with a RAM root, UFS mounted read-only.

Saving unknown. Risk: highest of all (root file system).

## 4. PCIe and Wi-Fi

### Why the root port says "ASPM not supported"
Our driver clears the L0s/L1 bits of the root port's `LNKCAP` on purpose [V] `ours:drivers/pci/controller/dwc/pci-exynos.c:556-590`. The pin `gpf0-0` is already muxed to hardware CLKREQ (function 2) [V] `exynos2100.dtsi:961-966`, `exynos2100-p3s.dts:690-694`.

### What the vendor does
All [V] `FK:drivers/pci/controller/dwc/pcie-exynos-rc.c`:
- Host setup (`:1652-1658`, `:1977-1980`): AUX clock frequency = 26 MHz, `L1_SUBSTATES_OFF` = `PCIE_L1_SUB_VAL`, port register `0x890` = `0x12000`.
- L1SS enable (`:2660-2735`): PHY PCS `0x180` = `0x0c`, PCS `0x114` = `0x18500000`; RC L1SS control (TCOMMON + enable); T_POWER_ON 130 us on both ends; LTR enable on both; EP L1 entrance latency 64 us; EP L1SS enable; RC `LNKCTL` = CCC + ASPM L1; EP `LNKCTL` = CCC + CLKREQ_EN + ASPM L1. No L0s. Disable writes PCS `0x180` = `0x0D` (`:2392`, `:2511`, `:2575`).
- Trigger: the Wi-Fi driver enables it after firmware download (`dhd_linux.c:9905-9910`, `PCIE_L1SS_CTRL_WIFI`).
- DT: `pcie_0` has `use-sicd`, INT 267000, `pmu-offset 0x71c`; no L1SS property [V] `SDT:14265-14300`.

Our driver has none of the L1SS, aux clock, PCS or LTR programming [V grep] and keeps the LNKCAP mask. The mainline code comment says L1/QCH support is unproven; our 2100 path also forces HSI1 gates and QCH requests on (`pci-exynos.c:146-168`), which may block CLKREQ-based clock-off [I].

### Wi-Fi power save (vendor bcmdhd)
[V] `FK:drivers/net/wireless/broadcom/bcmdhd_101_16/`: init/resume power mode `PM_FAST` (`dhd_linux.c:2105-2112`, `:10479`); Makefile flags `ENABLE_MAX_DTIM_IN_SUSPEND`, `MAX_DTIM_ALLOWED_INTERVAL=517`, `CUSTOM_SUSPEND_BCN_LI_DTIM=1`, `DISABLE_DTIM_IN_SUSPEND` (`Makefile:230-236`; which conditionals apply was not traced); PCIe runtime PM flag `DHD_PCIE_RUNTIMEPM` (`Makefile:138-143`, applicability likewise not traced). Ours: brcmfmac with power save on by default; keep it (0.04 A measured).

### Experiments
**P0**: `iw dev wlan0 get power_save`; `lspci -vvv` (LnkCap, LnkCtl, L1SubCap on both ends).

**P1** ASPM L1 only, 60 s, self-reverting. Run as one script; replace RP/EP with the two addresses from `lspci`:
```
#!/bin/sh
RP=...; EP=...
a=$(setpci -s $RP CAP_EXP+10.w); b=$(setpci -s $EP CAP_EXP+10.w)
systemd-run --on-active=60 sh -c "setpci -s $EP CAP_EXP+10.w=$b; setpci -s $RP CAP_EXP+10.w=$a"
sync; setpci -s $RP CAP_EXP+10.w=2:3; setpci -s $EP CAP_EXP+10.w=2:3
```
Writing LNKCTL works on the hardware even with LNKCAP masked [A]. Then P2: stop masking LNKCAP and add the vendor sequence in the driver; L1.2 last.

Saving unknown. Risk: Wi-Fi link lost (our only access), or an external abort on config/MMIO access that panics the kernel. Have the DP monitor/keyboard or a cable path ready.

## 5. USB

Vendor, with no cable: the role/OTG state machine calls `dwc3_core_exit`, drops the bus clock request, `pm_runtime_put_sync_suspend`, then disconnects the PHY [V] `FK:drivers/usb/dwc3/otg.c:448-481`; PHY power-off sets PMU isolation [V] `FK:drivers/phy/samsung/phy-exynos-usbdrd.c:1915-1922`. HSI0 then can power off (not `pd-boot-on`, `SDT:3053`), using EL3/PMUCAL save and restore.

Ours:
- dwc3 core forbids runtime PM at probe (upstream default) [V] `ours:drivers/usb/dwc3/core.c:2383`.
- The PHY driver forbids it on purpose for 2100 [V] `ours:drivers/phy/samsung/phy-exynos5-usbdrd.c:3132-3147`, and `pd_hsi0` is `samsung,always-on` [V] `exynos2100.dtsi:1502-1512`, because HSI0 has no save/power-down sequence.
- DT has `dis_u2_susphy_quirk` and `dis_u3_susphy_quirk` (PHY suspend disabled) [V] `exynos2100.dtsi:1556-1557`; `role-switch-default-mode = "peripheral"` [V] `exynos2100-p3s.dts:596`.

Smallest change: allow dwc3 runtime PM only; leave PHY and domain on. Later: drop the susphy quirks; powering the PHY or HSI0 off needs the save sequence (artifact 81 shows the lockup without it).

**B1** (no cable, do not plug one in during the test):
```
D=/sys/bus/platform/devices/10e00000.usb
systemd-run --on-active=120 sh -c "echo on > $D/power/control"
sync; echo auto > $D/power/control; sleep 5; cat $D/power/runtime_status
```
Saving unknown, probably small while PHY and domain stay on [A]. Risk: stall on a CMU_HSI0 access at resume (hang); no UFS involvement.

## 6. Other large items

### 6a. CPU idle and frequency
- `c2` (core off) is off unless `exynos2100_c2` is armed; the service `staging/idle/p3s-idle` does it, and skips it if `/etc/p3s-no-idle` exists or the previous boot died [V]. Whether it is installed and armed now is **not known**.
- **C1** (read only): `cat /sys/module/exynos_pmu/parameters/exynos2100_c2; grep . /sys/devices/system/cpu/cpu*/cpuidle/state1/{disable,usage,rejected,time}` twice, 60 s apart.
- **C2** (little cap): 
  ```
  F=/sys/devices/system/cpu/cpufreq/policy0; old=$(cat $F/scaling_max_freq)
  systemd-run --on-active=300 sh -c "echo $old > $F/scaling_max_freq"
  echo 1000000 > $F/scaling_max_freq
  ```
  A little cluster at 1.9-2.2 GHz while idle means either real wakeups or a schedutil/cpufreq-driver effect [I]. Also capture `top -H` and two `/proc/interrupts` snapshots. No energy model means no energy-aware scheduling [V].

### 6b. Power domains
We register six: aud (`always-on`), dpub, dpuf0, dpuf1, embedded_g3d, hsi0 (`always-on`) [V] `exynos2100.dtsi:1464-1512`. The stock DT has about 28 and boots only two (dpuf) "on" (`SDT:3085,3098`). What the bootloader left on has **not** been read; an unregistered domain stays as the bootloader left it [I].

Status registers: PMU base `0x15860000` + offset, bit 0 = on [V] `FK:drivers/soc/samsung/cal-if/exynos2100/flexpmu_cal_local_exynos2100.h` (`<name>_status[]`). Use these, not the stock DT node addresses, which differ.

| name | offset | name | offset | name | offset |
|---|---|---|---|---|---|
| aud | 1884 | hsi0 | 2484 | npus | 2c84 |
| csis | 1e84 | itp | 2604 | lme | 2d04 |
| vpc | 1f04 | m2m | 2684 | ssp | 2f84 |
| dns | 1f84 | mcsc | 2704 | embedded_ssp | 3004 |
| dpub | 2004 | mfc0 | 2784 | taa | 3104 |
| dpuf0 | 2084 | mfc1 | 2804 | mcfp0 | 3184 |
| dpuf1 | 2104 | npu00 | 2a84 | mcfp1 | 3204 |
| vpd0 | 2184 | npu01 | 2b04 | vts | 3284 |
| vpd1 | 2204 | npu10 | 2b84 | yuvpp | 3304 |
| embedded_g3d | 2304 | | | | |

**D1** (read only, one at a time): `for o in 1884 1e84 1f04 1f84 2004 2084 2104 2184 2204 2304 2484 2604 2684 2704 2784 2804 2a84 2b04 2b84 2c84 2d04 2f84 3004 3104 3184 3204 3284 3304; do echo "$o $(busybox devmem 0x1586$o 32)"; done`. PMU reads are assumed not to fault [A]; `/dev/mem` access on merged9 was not checked. Also `cat /sys/kernel/debug/pm_genpd/pm_genpd_summary`.

For each domain that reads on and has no user: register it in our DT without `always-on` only if our driver has its save sequence; otherwise it can hang on power-off (artifact 81). Never write the PMU by hand. Saving unknown.

`aud` is held on by us with no audio running [I]; a second candidate. With the screen blanked, check that the panel path really stops: vendor drops DISP/INT and hibernates DSI [V] `bts.c:1078-1100`; artifact 58 found our `simpledrm` path may keep scanning, and the state on merged9 was not checked.

### 6c. Cluster off and SICD
- Vendor modes: `cpd_cl0/1/2`, `dsupd`, `sicd`, target residency 10000 us [V] `SDT:13956-14000`. Ours has only per-core `c2`.
- Cluster off and SICD are the last CPU going down with a different `CPU_INFORM` hint (2 = CPD, 3 = SICD) [V] `flexpmu_cal_define_exynos2100.h:1-8`, plus PMU handshake sequences.
- SICD needs: the mode enabled; an allowed CPU as last man; all CPUs idle long enough; no cluster busy; every registered "idle IP" idle (PCIe, UFS, USB, display, DP report themselves) [V] `FK:drivers/soc/samsung/exynos-cpupm.c:255-285,705-745`; then `CPU_INFORM` = 3 and the wakeup mask (`0x3b44`), cleared on exit; `enter_sicd` itself is empty [V] `flexpmu_cal_system_exynos2100.h:203-214`, `exynos-cpupm.c:793-806`.
- So it needs a cpupm-like driver with busy tracking in PCIe, UFS, USB and display. The panel blocks nothing once hibernated; DP on blocks it (artifact 59).

No live experiment is proposed: a wrong entry hangs the SoC. Do cluster off (one little cluster) before SICD, after `c2` residency is shown to be good.

## Not found or not done
- ECT dump: no accepted-level lists for MIF or INT.
- The cause of the 0 kHz read-back (needs M1).
- INT voltage rail; INT `SET_INIT_FREQ` requirement.
- Live state of any power domain, `c2`, AHIT capability, LnkCtl.
- Vendor devfreq/BTS-core bandwidth requests; bcmdhd build conditionals.
- No public per-item power figures were looked for; every saving not measured here is unknown.
