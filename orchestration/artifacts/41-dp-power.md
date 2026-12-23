# 41. Power and heat with DP scanout running: code read

Code and vendor-reference reading only. No phone, no builds. **Nothing here is measured.** "Read" = seen in the
source. "Guess" = inference. There is no sourced mW figure for any block, so the saving sizes are guesses.

Paths: `dp.c` = `dp/p3s_dp/p3s_dp.c`; `kms/` = `dp/p3s_dpkms/`; `vreg` = `dp/ref/vendor/displayport_reg.c`;
`t2s` = `dp/ref/t2s/t2s_dp_probe.c`; `wt/` = `src/wt-merged/`. The vendor DECON/DPP/BTS source is **not** in
`dp/ref/`, so nothing on the display-controller side could be compared with the vendor driver.

## The fact that decides the ranking

**Read:** a KMS disable calls only `p3s_dp_scanout_stop()` (`kms/backend_decon2.c:322-326`), which runs
`cmd_decon_off()` (`dp.c:1895-1909`): DECON2 stop, SST1 video and MST off, `LH_PWR_ON` off (`dp.c:1854-1870`),
DECON/DPP writes undone (the KMS scanout buffer stays allocated). **The PHY, PLL, lanes, TXCLK, PHY clocks, CMU gates and isolation stay up**
until `cmd_restore()`.

The task says the stop "also leaves the link". If that means the link stayed up, the PHY, PLLs, lanes, clocks and
gates cannot be the main source of the reversible heat (they did not change). If it means the link was torn down,
they are still possible. **Settle this first** (M0).

The 1280x720 observation (66-73 C) also points at read volume (221 vs 498 MB/s, same wire timing), but it is
**confounded**: 1080p needs a CMA kernel (`35-dpkms-decon2.md:20-22`), so kernels and probably other conditions
differed.

## Rig for the measurements

- **Confounder to rule out first (guess):** if the phone powers the monitor or dock, stop blanks the sink and its draw
  falls, which alone could move battery current by hundreds of mA (PMIC and board heat, not SoC). A source-role case
  after replug is documented (`39-typec-replug.md:1`); whether it applies here is unknown. Note whether the monitor
  has its own supply, read `/sys/kernel/debug/max77705-typec/state` and `/sys/class/typec/port0/power_role`, and if
  possible repeat S1/S5 with a self-powered monitor.

- Same monitor, cable, charger state, battery level and room spot (`31-idle-heat.md`). Log all
  `/sys/class/thermal/thermal_zone*/temp` and `/sys/class/power_supply/*/current_now` for 10 min per state; let the
  phone cool between states. Stay under the 90 C guard of `stage.sh`.
- Manual states: turn DP-1 off in niri (`niri msg output DP-1 off`), link stays trained, then use
  `/root/dp/stage.sh decon ...`. Run `decon off` before turning the output on again. Arguments are hex.
- **`restore` alone is not an "off" state while `p3s_dpkms` is loaded:** its 10 s connector poll probes the sink and
  brings clocks, isolation, PHY and AUX up again (`dp.c:2815-2825`, `:2848-2861`; `kms/backend_decon2.c:218-222`).
  For a true off state stop niri and `rmmod p3s_dpkms` (its fini restores, `kms/backend_decon2.c:168`), or unplug.
- There is no generic register peek in debugfs. Available single reads: `recon` (PMU 72c/730, DP CMU gates and QCH,
  GPIOs), `canary` (a few PMA registers, `dp.c:613-616`), `recon2`, `decon stat` (also clears latched status bits),
  `status`. Output is in `dmesg`.

### M0. Ladder (run before changing anything)

| State | How | Adds |
|---|---|---|
| S0 | dpkms unloaded (or unplugged) | baseline |
| S1 | output off; `cat /sys/kernel/debug/p3s_dp/status` shows `trained 1`, `decon 0`, `stream 0` | PHY and link |
| S2 | `decon bg 000000` | DECON2 + SST1 video + LH, no DMA |
| S3 | `decon ram 40 40` (64x64) | DPP/DMA on, almost no reads |
| S4 | `decon ram 400 400` (1024x1024, about 252 MB/s; the page allocator limit is 4 MiB, `dp.c:2510`) | reads |
| S5 | niri, 1920x1080 idle (about 498 MB/s) | full reads |

S1-S0 = PHY. S2-S1 = DECON2 and video stream. S4/S5-S3 = DMA and DRAM. Battery current responds faster than
temperature. Also compare `/proc/interrupts` over 60 s in S1 and S5.

## Ranked candidates

### 1. Memory reads and the running DECON2/DPP pipeline (removed by stop)
- **Read:** linear XRGB8888, 1920x1080x4 at 60 Hz = 498 MB/s, continuous (`kms/backend_decon2.c:120`,
  `:293-299`; DECON2 rescans by itself, `:333-338`). No Exynos 2100 devfreq driver was found in `wt/drivers/devfreq`,
  so memory clocks presumably stay where the bootloader left them.
- **Vendor:** not comparable (no DECON/BTS source). **Guess:** stock compresses buffers and scales clocks.
- **Saving (guess):** the largest SoC-side item that stop removes.
- **Options:** a 1280x720 buffer (already a path, `kms/backend_decon2.c:141-149`, costs resolution); a 16 bpp format
  (halves reads; format code and KMS changes, untested); longer term compression. Risk: low for 720p, medium otherwise.
- **Confirm:** M0, S3 vs S4 vs S5.

### 2. SST1 video stream and LH (removed by stop)
- **Read:** matches the vendor: stream + `VIDEO_EN` (`vreg:1681-1686`), LH power (`vreg:1390-1450`), both off on stop.
  8 bpc on both DECON (`dp.c:1998`) and SST1 (`dp.c:1441`). No change proposed. Sized by S2-S1 together with DECON2.

### Persist across scanout stop: idle-link cost, not the reversible heat

**3. Four lanes where two suffice.**
- Read: default `lanes=4` (`dp.c:105`); 1080p60 8 bpc is 3.56 Gbit/s, 2 lanes HBR carry 4.32. Pin C keeps all lane
  enables `0xf` regardless of count (`dp.c:645-647`, `:1052`); the vendor does the same by pin assignment
  (`vreg:213-287`).
- Saving (guess): small. `lanes=2` alone may not power lanes 2/3 down; that needs `CMN00B8/00B9` masking (code).
- Risk: low for the parameter (2-lane pin C untested here); medium for masking.
- Test: output off, `echo 2 > /sys/module/p3s_dp/parameters/lanes`, `stage.sh restore`, output on. Check
  `train: RESULT OK ... lanes 2`, then `canary` for `CMN00B8/B9`; compare S1.

**4. DP PCLK and GTC gates forced on.**
- Read: `cmd_gates` sets manual + on, clears auto gating and `QCH_ENABLE` (`dp.c:507-519`). The vendor clock tables
  define QCH control for both (`dp/ref/vendor/cmucal-qch.c:560-561`); that stock runs them in auto mode is inferred.
- Saving (guess): very small. Risk: medium (an access to a gated block can hang the bus).
- Check: `recon`.

**5. `ROPLL_EN` override.**
- Read: we set CMN0051 bit 6 (`dp.c:677`, `:1080`); vendor `phy_init_setting` does not (`vreg:196-211`). The comment
  at `dp.c:124-126` says it follows t2s for the DECON2 pixel clock.
- Saving (guess): none to small (the link itself runs from ROPLL). Risk: medium (may lose the pixel clock or picture).
- Test: `echo 0 > .../parameters/ropll`, `restore`, output on; check `decon stat` fps.

**6. Other state held until restore:** four PHY clocks (`dp.c:477-505`), PMU 0x730 isolation release
(`dp.c:555-585`), AUX enabled, PHY powered with no sink use while the output is off. The vendor deinitialises and powers
the PHY down on its HPD-off path (`dp/ref/vendor/displayport_drv.c:1705-1706`, `vreg:1473-1501`); we could do the
same on a long output-off. Saving = S1-S0.

## Checked and not a cause (read)

- **Post-training power-down bits:** none found that the vendor sets and we miss. `AUX_POWER_DOWN` and
  `CLKGATE_DISABLE` are defined (`dp/ref/vendor/regs-displayport.h:127`, `:136`) but not used in
  `displayport_reg.c` or `displayport_drv.c`. We write only `PN_INV` and timeout mode to `AUX_CONTROL`
  (`dp.c:733`, `:766`).
- **DECON2 0x060-0x068, omitted by `decon2_init`** (`dp.c:1955-1972`; Android capture `0x3011, 0x11, 0xffffffff`,
  `t2s:1452-1454`): **inferred** to be interrupt enables and a timeout, because the bits match `INT_PEND` (13, 12, 4)
  and `INT_PEND_EXTRA` (4, 0) at 0x070/0x074 (`dp.c:2111-2119`). Names not confirmed. Not a power lever.

- **Per-frame interrupts or logging:** `p3s_dp` requests no IRQ. "frame done" and "vsync" lines come from
  `decon_report()`, called once per start (`dp.c:2345`) and on `decon stat` (`dp.c:2229`). The DPP/DMA IRQ enables
  are set in hardware (`dp.c:2060`, `:2074`), but no enabled kernel node or driver for them was found in the p3s DT (the one other node with DECON clocks,
  the DSIM backlight, is disabled: `wt/.../exynos2100.dtsi:1565-1572`).
  Confirm with `/proc/interrupts`.
- **`wlog`:** logs on writes only (`dp.c:354`; `DEBUG` is defined at `dp.c:47`). Nothing writes during a static scanout.
- **KMS:** no vblank, no timer, no work item; the copy runs only per commit (`kms/drv.c:146`), flush is `wmb()`.
  The 10 s connector poll does no AUX traffic during scanout (`dp.c:2848`).
- **SSC:** off on both sides (`dp.c:113`, `vreg:1468`).
- **TX swing / pre-emphasis:** not forced; training starts at 0/0 and follows the sink (`dp.c:1198-1278`). The vendor
  value table itself is not in `dp/ref`. See `sink wants swing=` in `dmesg`.
- **Unused windows/channels:** all 16 DECON2 wincons are disabled before one is enabled (`dp.c:2006-2009`).
- **DPU clocks and power domains:** held by the `simple-framebuffer` node
  (`wt/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts:27-39`), not by our module; unchanged by start/stop.

## Separate bug, low rank for power

No `drm_vblank_init`, so flips complete at once (`kms/drv.c:7-12`). That explains niri's "got vblank after
6.66 ms". Under animation it causes extra CPU copies and tearing; with no commits it costs nothing.

## Not checked

- DPUB/DPUF0 clock mux and divider rates (inherited from the bootloader): not read, so whether a faster parent than
  needed is selected is unknown.
- Vendor DECON/DPP/BTS behaviour (source absent) and the vendor PHY tune table.
