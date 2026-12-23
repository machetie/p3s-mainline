# gs101 takeover KMS driver vs Exynos 2100 display hardware (port to p3s)

Read-only source comparison. Nothing was built, run or flashed; no phone was contacted.

## Verdict

**Matches with listed changes.** The registers the gs101 driver touches sit at the same offsets inside each block on Exynos 2100, with the same bit layouts except three window-related fields. As written it will **not** work on p3s: window discovery, the clock names, DSIM ownership, the panel binding and the buffer memory need changes. Nothing here has been run on p3s hardware.

Recommended base: the gs101 DECON and DPP code (not its DSI host), with t2s's `exynos2100_scanout.c` as the hardware reference and our `exynos_dsim_bl.c` staying the only DCS sender.

## Sources and tags

| Tag | Source |
|---|---|
| P | `denialwm/linux-perpetua@40fbc179` (branch `perpetua/v7.3`), `drivers/gpu/drm/exynos/` unless a full path is given |
| S | `exy2100/android_kernel_samsung_universal2100@lineage-23.2`, `drivers/video/fbdev/exynos/dpu30/` (`cal_2100/` for registers) |
| G | `oberdfr/google-modules_display_samsung`, `cal_9845/` (third-party mirror of Google's driver, default branch; not AOSP itself) |
| T | `jimmycarles9991-glitch/t2s-mainline-linux@46e6a90`; line numbers are lines of `kernel/patches/0100-t2s-intree.patch` |
| O | our tree `src/wt-extdisp@3de0e3647` |

`S .../dpu.dtsi` = `arch/arm64/boot/dts/exynos/vendor/exynos2100-dpu.dtsi`.

## 1. What the gs101 driver does

**Probe order.** Three platform drivers joined by the component framework.
- DPP: maps `dma` and `dpp` banks, sets a 32-bit DMA mask, enables all its clocks, records `RDMA_IMG_SIZE` as the boot size, logs the state (P `gs101_drm_dpp.c:244-288`).
- DSI: enables clocks, saves `CMD_TE_CTRL1` and `UNDERRUN_CTRL`, registers a `mipi_dsi_host` (P `gs101_drm_dsi.c:474-523`). It adds its component only when a panel attaches (`:111-132`).
- DECON: maps `main`, `win`, `wincon`; gets the `frame-done` IRQ and the `google,dpps` channel; enables `pclk`, `busp`, `busd`; reads the bootloader window; requests the IRQ (P `gs101_drm_decon.c:438-539`).

**State adopted from the bootloader.** DECON `VERSION`, `GLOBAL_CON`, `TRIG_CON`, `INT_EN` are only logged (`decon.c:506-510`). It scans 6 windows and takes the first enabled one with `CHMAP == 0`; width and height come from `WIN_START/END_POSITION` (`decon.c:412-436`). No window means probe fails (`:519-521`; gs201 alone may fall back to the DPP size, `:514-517`).

**Flip.** DPP writes format (`RDMA_IN_CTRL_0` bits 13:8), `SRC_SIZE` (height, pitch/4), `SRC_OFFSET`, `IMG_SIZE`, `BASEADDR_Y8` (`dpp.c:153-171`). Then `atomic_flush` writes `SHD_REG_UP_REQ = GLOBAL|CMP|WIN[5:0]`, clears `HW_TRIG_MASK_DECON`, sets `HW_TRIG_EN` (`decon.c:156-173,333`). The page-flip event is armed via `exynos_crtc_handle_event` (`:336`). It does not read back the shadow registers to confirm the latch.

**Vblank / TE.** One IRQ, frame-done. `INT_EN = bit0 | bit13`, pending is write-1-to-clear (`decon.c:140-154,352-368`). In command mode the DECON hardware trigger starts a transfer on each panel TE (`decon.c:5-8`); the TE pin is muxed by DT pinctrl (`arch/arm64/boot/dts/exynos/google/gs101.dtsi:2364-2366`). No TE interrupt is requested.

**DSC.** DECON DSC registers are never touched; the bootloader's setup is kept. DSIM `CPRS_EN` is only reported (`dsi.c:413-422`).

**Blank / unblank and panel commands.** CRTC disable only masks the trigger; the panel keeps its last frame (`decon.c:207-219`). Plane disable scans a black buffer of the boot size (`dpp.c:180-196,216-226`). Panel commands come from a separate `drm_panel` driver through the DSI host. The Pixel 6 one (`s6e3fc3`) skips `prepare` while the panel is still as the bootloader left it, and sends display-off and sleep-in on disable/unprepare (P `drivers/gpu/drm/panel/panel-samsung-s6e3fc3.c:194-265`). The host sends in LP mode without PKT_GO or a blanking-window wait (`dsi.c:209-276`).

**DT needs.** `decon0` (`reg` main/win/sub/wincon, IRQs, 3 DPU clocks, TE pinctrl, `google,dpps`, port), `dpp0` (dma+dpp, 4 clocks), `dsim0` (2 clocks, port, panel child with reset and supplies), `cont_splash_mem` (`gs101.dtsi:2315-2375`, `gs101-oriole.dts:260-285`). No power-domain or IOMMU property appears in those three display nodes.

**Features.**
- One primary plane, `XRGB8888` only (`decon.c:82-84,379`). No cursor, no overlay, no blending.
- Mode size fixed to the boot window (`decon.c:222-232`); no scaling (`:275-279`).
- Refresh switching (60/120) through custom panel-bridge hooks (`decon.c:249-262`, `dsi.c:288-392`, P `drivers/gpu/drm/bridge/panel.c:236-281`).
- GEM, atomic and PRIME come from the exynosdrm core; with a gs101 DECON the DRM device has no render node (P `exynos_drm_drv.c:127-155`).
- **No DisplayPort and no DECON1/2 support.** The CRTC is `EXYNOS_DISPLAY_TYPE_LCD` only (`decon.c:386-388`).

## 2. Register comparison, gs101 (cal_9845) vs Exynos 2100 (cal_2100)

Block bases move: DECON main/win/sub/wincon `0x1c30/31/32/33_0000` becomes `0x19f0/f1/f2/f3_0000` (S `dpu.dtsi:692-697`; `gs101.dtsi` decon0 `reg`); DPP DMA `0x1c0b0000` becomes `0x19cb0000 + 0x1000*ch`, DPP `0x1c0d0000` becomes `0x19cd0000 + 0x1000*ch` for ch 0-7 (S `dpu.dtsi:47-89`), ch 8-15 at `0x1aeb0000` (`:318-531`); DSIM `0x1c2c0000` becomes `0x19ec0000` (S `dpu.dtsi:647-650`). The `cal_2100` header comment still lists gs101-style addresses; do not use it.

Evidence column: **t2s** = that register was exercised on real Exynos 2100 by T; **p3s** = our tree uses it on p3s; **hdr** = headers only. Line numbers are `gs101 (G) / 2100 (S cal_2100)`.

| # | Register / field | Offset, layout | Result | Evidence |
|---|---|---|---|---|
| 1 | DECON bank layout | main, win, wincon | MOVED (base only) | p3s/t2s for main |
| 2 | `DECON_VERSION` | 0x0000 | SAME | hdr, regs-decon.h 77/91 |
| 3 | `GLOBAL_CON` (read) | 0x0020 | SAME | p3s, 83/97 |
| 4 | `TRIG_CON` | 0x0030 | SAME | p3s, 97/111 |
| 5 | `HW_TRIG_MASK_DECON` | bit 4 | SAME | p3s, 112/125 |
| 6 | `HW_TRIG_EN` | bit 0 | SAME | p3s, 116/129 |
| 7 | `SHD_REG_UP_REQ` | 0x0050 | SAME | t2s, 138/155 |
| 8 | `..._GLOBAL` | bit 31 | SAME | hdr, 139/156 |
| 9 | `..._CMP` | bit 20 | SAME | hdr, 142/159 |
| 10 | window update mask | gs101 `0x3F` (6 windows); 2100 `0xFFFF` | **DIFFERENT** | t2s writes `BIT(2)`; 144/161 |
| 11 | `DECON_INT_EN` | 0x0060 | SAME | hdr, 146/163 |
| 12 | `INT_EN_FRAME_DONE` | bit 13 | SAME | hdr, 149/166 |
| 13 | `INT_EN` master | bit 0 | SAME | hdr, -/169 |
| 14 | `DECON_INT_PEND` | 0x0070, W1C | SAME | t2s, 166/183 |
| 15 | `INT_PEND_FRAME_DONE` | bit 13 | SAME | t2s, 169/186 |
| 16 | `WIN_START_POSITION` | win + 0x1000*n + 0x0C | SAME | hdr, 491/547 |
| 17 | `WIN_END_POSITION` | + 0x10 | SAME | hdr, 495/551 |
| 18 | position fields | Y 29:16, X 13:0 | SAME | hdr, 492-497/548-553 |
| 19 | `DECON_CON_WIN` | wincon + 0x1000*n + 0 | SAME | hdr, 519/575 |
| 20 | `WIN_EN` | bit 0 | SAME | hdr, 524/579 |
| 21 | `WIN_CHMAP` | gs101 bits 6:4; 2100 bits 7:4 | **DIFFERENT** | hdr, 520-522/576-577 |
| 22 | window count | gs101 driver loops 6; 2100 has 16 | **DIFFERENT** | S `decon.h:65`, `dpu.dtsi:706` |
| 23 | `RDMA_ENABLE` (read) | 0x0000 | SAME | hdr, regs-dpp.h 34/34 |
| 24 | `RDMA_IN_CTRL_0` | 0x0008 | SAME | hdr, 79/79 |
| 25 | image format field | bits 13:8 | SAME | hdr, 85-86/85-86 |
| 26 | format codes 0 and 4 | see note | SAME value | hdr |
| 27 | `RDMA_SRC_SIZE` | 0x10, H 31:16, W 15:0 | SAME | t2s, 143/143 |
| 28 | `RDMA_SRC_OFFSET` | 0x14, 14-bit | SAME | hdr, 149/149 |
| 29 | `RDMA_IMG_SIZE` | 0x18, 14-bit | SAME | hdr, 155/155 |
| 30 | `RDMA_BASEADDR_Y8` | 0x40 | SAME | t2s, 173/173 |
| 31 | `GLB_DPU_DMA_VERSION` (read) | 0xF00 | SAME | hdr, 397/399 |
| 32 | `DPP_COM_VERSION` (read) | 0x0000 | SAME | hdr, 678/742 |
| 33-37 | DSIM `VERSION`, `LINK_STATUS1`, `DPHY_STATUS`, `CLK_CTRL`, `ESCMODE`+`CMD_LPDT`(7) | 0x00, 0x0C, 0x1C, 0x20, 0x2C | SAME | p3s, regs-dsim.h |
| 38 | `UNDERRUN_CTRL` | 0x34 | SAME | hdr |
| 39 | `CONFIG`, `CPRS_EN`(19), `VIDEO_MODE`(18) | 0x4C | SAME | p3s/hdr |
| 40 | `INTSRC`, bits 29, 28, 27, 18 | 0x50 | SAME | p3s |
| 41-43 | `PKTHDR` (ID, DATA0/1, BTA bit 24), `PAYLOAD`, `RXFIFO` | 0x58, 0x5C, 0x60 | SAME | t2s/p3s |
| 44 | `FIFOCTRL`, bits 12, 11, 9 | 0x68 | SAME | p3s/hdr |
| 45 | `CMD_TE_CTRL1` (31:16, 15:0) | 0x88 | SAME | hdr |

**Score: 45 rows, 41 SAME, 1 MOVED, 3 DIFFERENT, 0 MISSING. About 91 % identical, 93 % counting the base move.** This counts register rows, not the probability of working. Rows 33-37 and 41-43 are grouped lines that stand for one row per number.

**Row 26, format codes.** The two headers give the same numbers opposite byte-order names (S `regs-dpp.h:87-94` vs G `regs-dpp.h:95-102`). On 2100, `BGRA8888` in `format.c:60-62` uses code 0 and `BGRX8888` in `format.c:116-118` uses code 4; the vendor fbdev boot path programs `DECON_PIXEL_FORMAT_BGRA_8888` (S `decon_core.c:5801`), and our framebuffer node is `a8r8g8b8`. That fits the driver's 0 = ARGB and 4 = XRGB in memory (`dpp.c:50-51`). Unresolved: Google's own gs101 table maps `DRM_FORMAT_XRGB8888` to code 7 (G `../exynos_drm_format.c:77-78`), and Samsung's `format.c:74-76` maps its `XRGB_8888` to 7. Settle it on the phone: read `RDMA_IN_CTRL_0` bits 13:8 as the bootloader left them for the `a8r8g8b8` splash. T never writes the format, so it confirms nothing here. A wrong code shows as swapped channels, not a hang.

**Cross-check with T's three bases** (`0x19f00000`, `0x19cb1000`, `0x19ec0000`; T DT `kernel/dts/exynos2100-t2s-firstlight-v113.dts`, node `x2100_scanout`): all agree with `dpu.dtsi`. T flips with `BASEADDR_Y8` + `SRC_SIZE` + `SHD_REG_UP_REQ = BIT(2)` (T 3141-3151), reads the latched copy at DMA+0x400 (T 2811-2828), and uses SPI 250 = frame-start, 249 = frame-done. Vendor DT order for DECON0 is frame-start, frame-done, extra, TE GPIO (`dpu.dtsi:698-702`).

### Every place that needs change

1. `decon.c:68,417`: 6 windows to 16.
2. `decon.c:50,165`: `WIN_ALL` `GENMASK(5,0)` to `GENMASK(15,0)`, or only the adopted window's bit.
3. `decon.c:65`: CHMAP mask `0x7` to `0xF`.
4. `decon.c:426`: drop `CHMAP == 0`; match the channel given by the DT `dpp` node. CHMAP holds the DPP id on 2100 (S `decon_core.c:5789`, `cal_2100/decon_reg.c:587-593`).
5. `decon.c:440-444`: clock names `pclk/busp/busd`; p3s has `AD_APB_DECON_MAIN_PCLKM` and `ACLK_DECON`. Use `devm_clk_bulk_get_all_enabled`.
6. `decon.c:473-476`: keep requiring `win`/`wincon`; `reg` sizes 0x10000.
7. `dpp.c:278-279`: drop the `DPP_COM_VERSION` and `0xF00` reads for the first boots (T never touched the DPP bank or that offset on channel 1).
8. `dsi.c`: do not use as is (section 3). Dropping it also means removing from `decon.c` the `gs101_drm_dsi.h` include (`:39`), the refresh-switch calls (`:241-264,309-331`, `gs101_dsi_*`) and, unless the new encoder calls it, the `set_trigger` op (`:175-192,349`).
9. Compatibles and Kconfig names (`samsung,exynos2100-*`).

## 3. Design comparison

| Feature | gs101 (P) | t2s scanout (T) | ours (O) |
|---|---|---|---|
| Atomic KMS + GEM | yes, exynosdrm core | yes, simple-pipe + GEM DMA | simpledrm, CPU copy |
| Vblank | frame-done IRQ | frame-start and frame-done IRQs | none |
| Flip completion checked | no | yes, shadow read-back, queued flip | n/a |
| Scanout buffers for Panfrost (kmsro: dumb buffers made on the KMS card, then imported by Panfrost) | contiguous only, forced without IOMMU (mainline-v7.3 `exynos_drm_gem.c:213-219`) | GEM DMA dumb buffers from the carveout | no zero-copy scanout |
| Import of a Panfrost-allocated BO | only if contiguous (mainline-v7.3 `exynos_drm_gem.c:425-451`) | GEM DMA helpers (same limit) | n/a |
| Window/size discovery | reads hardware | hard-coded 1080x2400, window 2 | from DT |
| DPMS | trigger mask; panel via `drm_panel` | full s6e3fab sleep/on sequences (T 3017-3085) | backlight driver: 0x28/0x10, SWRESET, wake replay |
| DSC PPS re-send | panel driver's job (s6e3fc3 does not) | yes, t2s PPS (T 2977, 3037) | yes, p3s PPS + calibration (`exynos_dsim_bl.c:306,1296-1412`) |
| 120 Hz | generic hook | yes, DCS 0x60 (T 3086-) | has `fps` slice tables (`:285`), no KMS mode |
| Second pipe / DP | none | DECON2/DPP2 CRTC (T 3372-) | none |

**Better base: gs101 DECON + DPP.** It discovers the bootloader window, uses full atomic helpers with real modes, and is small. T is hardware-proven on this SoC and is the faster route to a first picture, but hard-codes the t2s panel, mixes DP code into the driver, and sends its own DCS. Take from T: shadow read-back before completing a flip, the 64-pixel pitch padding idea (not needed at 1440, 5760 B is already 64-byte aligned), SPI 249, and the register measurements.

**Combining: yes, with these constraints.**
- `backlight@19ec0000` already claims DSIM (O `exynos2100.dtsi:1516-1526`), so `dsi.c:494` (`devm_platform_ioremap_resource`) would return `-EBUSY`, and there would be two DCS senders.
- The gs101 host never binds a DRM device without a `drm_panel` child (`dsi.c:111-132,424`).
- First step: drop `dsi.c`, add a virtual DSI encoder/connector with one fixed 1440x3200 mode to the DECON driver (as T does). Later, turn `exynos_dsim_bl` into a real `mipi_dsi` panel driver.
- `TRIG_CON` gets unsynchronised writers: simpledrm quirk, the backlight driver's mask/unmask (`exynos_dsim_bl.c:398-415`), and the DECON driver, which unmasks on **every flush** (`decon.c:333`). A flip during a wake or sleep sequence would break the backlight driver's masked window. Make DECON the single owner and export a mask/unmask call.
- KMS DPMS will not by itself call the backlight driver's blank path; wire it from encoder enable/disable.
- `exynos_dsim_bl` finds DECON through the `simple-framebuffer` node (`:1799-1815`), so keep that node.

## 4. p3s specifics

- **DSC.** 1440x3200, slice 720x40, two slices (PPS bytes, `exynos_dsim_bl.c:306-318`); stock DT has `dsc_cnt = 2`, i.e. two encoders (decompiled `p3s_r22.dts:9097-9100`, session scratch copy). The takeover driver leaves all of it alone. FHD/HD modes are out of scope.
- **Trigger.** The bootloader leaves it masked; O already unmasks it (`drivers/gpu/drm/sysfb/simpledrm.c:930-970`, DT `samsung,decon-trig`).
- **Which window/channel: unknown on p3s.** T saw window 2 fed by DMA1. Vendor Linux would use `default_win = 13`, `default_ch = 1` (`dpu.dtsi:707-708`), which says nothing certain about the bootloader. I found no definition of `DPU_CH2DMA` in the 2100 sources, so identify the channel by which DMA page holds `0xfa000000`.
- **SysMMU.** The vendor writeback (`dpp@0x19CBC000`) and DSIM nodes use `sysmmu_d0/d1_dpuf0/1` (`dpu.dtsi:602-607,655-660`). O has no DPU IOMMU node; scanout of physical `0xfa000000` works, and T latched `0xfb000000`, so it behaves as bypass. Buffers must be physically contiguous and below 4 GiB (`dpp.c:136,265`).
- **S2MPU / hypervisor: main open risk.** T only ever scanned out from its `0xfa000000` carveout. Its S2MPU code *attempts* to open DPU windows for DP, including that carveout and the DPUF0 SysMMUs at `0x19d00000/0x19d10000`, and records SEA panics on SysMMU reads without a window (T 122141-122185). Its own comments record that a plain DPU `SET_S2MPU` returned `0x702` and that `pd-dpub` has no S2MPU block, with further wake/restore experiments after that (T 122268-122277). Whether DPU DMA can read arbitrary DRAM on p3s is unproven. If reads outside the carveout are blocked, no working mitigation is known and two 32 MiB coherent slots (or a smaller custom allocator in the 80 MiB) is the ceiling. Step 6 below decides whether a compositor can run.
- **Memory.** One frame is 18,432,000 B. From `0xfa000000` to the next reservation at `0xff000000` (O `exynos2100-p3s.dts:329-330`) is 80 MiB. A `no-map` coherent pool rounds each buffer to a power of two, 32 MiB (`kernel/dma/coherent.c:145,155` in `src/mainline-v7.3`), so only 2 buffers fit, not enough with the black buffer. CMA has no such rounding, but the p3s DT and rescue defconfig name no CMA pool, and a reusable CMA over the live splash would be overwritten at boot. `exynosdrm` also needs `of_reserved_mem_device_init` on the DPP device if a dedicated pool is used.
- **Clocks and power.** simpledrm holds 6 clocks and `pd_dpub`, `pd_dpuf0`, `pd_dpuf1` (O `exynos2100-p3s.dts:33-39`) and releases them when the new driver removes it (`aperture_remove_all_conflicting_devices`, P `exynos_drm_drv.c:329`). The new nodes must hold all of them. If the adopted channel is 8-15 it also needs DPUF1 clocks, which O does not list today.

### Read the bootloader state from the live phone

Run as root on the p3s mainline kernel with the panel lit. Needs `/dev/mem` and busybox `devmem`; whether `STRICT_DEVMEM`/`IO_STRICT_DEVMEM` blocks these claimed regions was not checked. All commands are reads. Read only these DECON and DPUF0 addresses: not the SysMMUs, DPP bank, DPUF1 (`0x1aeb....`) or DP blocks. A read of an unpowered or protected block can hang or panic the phone.

```sh
r() { printf '%s %s\n' "$1" "$(busybox devmem $1 32)"; }
# DECON0: version, global, trigger, TE count, shadow req, int en, int pend
for a in 0x19f00000 0x19f00020 0x19f00030 0x19f00038 0x19f00050 0x19f00060 0x19f00070; do r $a; done
# 16 windows: wincon, start, end
n=0; while [ $n -lt 16 ]; do
  r $(printf '0x%x' $((0x19f30000+n*0x1000)))
  r $(printf '0x%x' $((0x19f1000c+n*0x1000)))
  r $(printf '0x%x' $((0x19f10010+n*0x1000)))
  n=$((n+1)); done
# DPUF0 DMA channels 0-7: enable, ctrl0, src size, offset, img size, base
c=0; while [ $c -lt 8 ]; do
  for o in 0x0 0x8 0x10 0x14 0x18 0x40; do r $(printf '0x%x' $((0x19cb0000+c*0x1000+o))); done
  c=$((c+1)); done
# DSIM: config, underrun, TE window
for a in 0x19ec004c 0x19ec0034 0x19ec0088; do r $a; done
```

Expected: one `wincon` with bit 0 set, CHMAP = bits 7:4, end = (1439, 3199) i.e. `0x0c7f059f`; one DMA channel with base `0xfa000000`, `SRC_SIZE 0x0c8005a0`; `RDMA_IN_CTRL_0` bits 13:8 = the splash format code. Do one channel first: reading all eight assumes every DPUF0 page answers, which T did not establish.

## 5. Port plan

**Files to carry** (from P): `gs101_drm_decon.c`, `gs101_drm_dpp.c`, `gs101_drm_dpp.h` renamed to `exynos2100_drm_*`; hunks from `exynos_drm_drv.c` (component entries, KMS-only driver pick), `exynos_drm_drv.h` (driver externs, `set_trigger` op), `Kconfig`, `Makefile`; the two binding YAMLs. Also needed, from the diff against `src/mainline-v7.3`: in `exynos_drm_drv.c` the `aperture_remove_all_conflicting_devices` call after `component_bind_all` (P `:323-331`, plus `#include <linux/aperture.h>`; mainline has none) and the `EXYNOS_DRM_DRIVER_OPS` KMS-only driver; in `exynos_drm_dma.c` the two `device_iommu_mapped(dev)` checks (P `:103-107,130`), which matter if `CONFIG_EXYNOS_IOMMU` is on for another block. The commits adding those two hunks were not identified. `exynos_drm_crtc.c` is identical; `bridge/panel.c` differs only for the refresh hooks. Source commits: `265b445f1f` (DPP), `d9fe35c01c` (DECON), `befe9632aa`, `574be5cd48`, `ba1f690fe8` (DSI), `37358a1d77` (gs201, refresh switching; also touches `exynos_drm_fb.c`). Leave out DSI, `bridge/panel.c` and the gs201 paths.

**Ordered changes**
1. Run the dump above; record window, channel, format code, refresh (TE count).
2. Add the files; apply changes 1-7 and 9 from section 2; add a `probe_only` module parameter that makes **both** the DPP and DECON probes dump state and return `-ENODEV` before `component_add`.
3. Enable `CONFIG_DRM_EXYNOS` and the new option; add the DT nodes.
4. Boot with `probe_only` (test 1).
5. Add the virtual encoder/connector and TRIG ownership in `exynos_dsim_bl`; reserve buffer memory.
6. First flip from a buffer inside `0xfa000000..0xfeffffff`; then test an address elsewhere (S2MPU).
7. Latch read-back, DPMS, then 120 Hz (needs the panel's calibration slices, not just DCS 0x60).

**DT draft** for `exynos2100-p3s.dts` (inside the same parent as the `exynos2100.dtsi` SoC nodes; not compiled; channel 1 is a placeholder until the dump):

```dts
&{/soc} {
	dpp1: dpp@19cb1000 {
		compatible = "samsung,exynos2100-dpp";
		reg = <0x19cb1000 0x1000>, <0x19cd1000 0x1000>;
		reg-names = "dma", "dpp";
		clocks = <&cmu_dpuf0 CLK_GOUT_DPUF0_ACLK_DMA>,
			 <&cmu_dpuf0 CLK_GOUT_DPUF0_ACLK_DPP>,
			 <&cmu_dpuf0 CLK_GOUT_DPUF0_ACLK_C2SERV>,
			 <&cmu_dpuf0 CLK_GOUT_DPUF0_AD_APB_DMA_PCLKM>;
		clock-names = "dma", "dpp", "c2serv", "pclk";
		power-domains = <&pd_dpuf0>;
	};

	decon0: display-controller@19f00000 {
		compatible = "samsung,exynos2100-decon";
		reg = <0x19f00000 0x1000>, <0x19f10000 0x10000>,
		      <0x19f30000 0x10000>;
		reg-names = "main", "win", "wincon";
		interrupts = <GIC_SPI 249 IRQ_TYPE_LEVEL_HIGH>;
		interrupt-names = "frame-done";
		clocks = <&cmu_dpub CLK_GOUT_DPUB_AD_APB_DECON_MAIN_PCLKM>,
			 <&cmu_dpub CLK_GOUT_DPUB_ACLK_DECON>;
		clock-names = "pclk", "aclk";
		power-domains = <&pd_dpub>;
		samsung,dpps = <&dpp1>;	/* rename google,dpps */
	};
};
```

Check the parent path and that `/soc` exists under that name. `pd_dpuf1` has no holder in this draft: either attach two domains on the DPP device (`devm_pm_domain_attach_list`) or prove it is unnecessary. No TE pinctrl is given; the bootloader's mux is relied on.

**First test (expected observable).** Boot with `probe_only`; simpledrm stays and the screen is unchanged. `dmesg` shows the DPP line with `base 0xfa000000` (`dpp.c:276-283`), the DECON `version/global/trigger/int` line (`decon.c:506-510`) and a line per window (`:422-424`, 16 of them) with one enabled 1440x3200. The guard must cover both probes: the component master matches every present component device (P `exynos_drm_drv.c:248-270`), `exynos_drm_bind` has no check for zero CRTCs (`:296-340`), so DPP alone (or DPP + DECON) would bind, remove simpledrm and leave a DRM card with no connector, releasing simpledrm's clocks and power domains. The probes' `-ENODEV` also releases their own clocks; simpledrm still holds its set. Second test: `modetest` page flip; expect colour bars correct in channel order and about 60 (or 120) flip events per second.

**Effort and risk (judgement, not measured).** A few hundred changed lines and several flash/boot cycles. Register risk low. Risks: S2MPU on buffers outside the splash region (high impact, unknown), TRIG races with the panel driver (medium), clock/power handover when simpledrm goes (medium), buffer memory below 4 GiB (medium).

**DisplayPort.** This route gives only the KMS framework (component master, GEM, atomic). The gs101 driver adopts an already-running DECON and refuses an unconfigured one (`decon.c:14-15`), while DECON2/DPP2 for DP is not set up by the bootloader as far as these sources show. DP still needs T's DECON2/DPP2 init, DP controller/PHY, S2MPU windows and a second CRTC.

## 6. Licence and provenance

- `gs101_drm_decon.c`, `dpp.c`, `dsi.c`, `dpp.h`, `dsi.h` carry `SPDX-License-Identifier: GPL-2.0-only` (line 1 of each); the Kconfig/Makefile too. Compatible with our kernel tree.
- Commit messages of `d9fe35c01c` and `befe9632aa` state that register layouts follow the vendor reference code, "read as documentation; no code is taken from it". This is the author's statement; I did not check it.
- Original commits are authored as "Noswad"; the gs201/refresh commit `37358a1d77` by "coffeecode", with a `Signed-off-by`. `d9fe35c01c` and `befe9632aa` have **no** `Signed-off-by` (`265b445f1f` also lacks one). Fine for carrying, a gap for any upstream submission.
- T's driver declares `SPDX GPL-2.0` and `MODULE_LICENSE("GPL")`.
- Keep attribution (repo and commit hashes) in our commit messages.

## Could not access / not verified

- No live phone: p3s window, DMA channel, CHMAP, format code, refresh rate, SysMMU state and S2MPU behaviour are all unmeasured.
- AOSP `kernel/google-modules/display` itself; a third-party mirror was used and its branch may be newer than the Pixel 6 one.
- A definition of `DPU_CH2DMA` / `DPU_DMA2CH` for 2100.
- Mesa source for the kmsro pairing with exynosdrm (local clone is partial). Report 19 (line 109) records exynosdrm + Panfrost pairing on the Pixel 6; not tested here.
- `drm_panel.h` and `exynos_drm_fb.c` differences in P; the DPU SysMMU stock node and reset behaviour; whether `/dev/mem` reads are permitted on our running kernel.
- Panel timing details of the stock p3s DT beyond the DSC properties.
- Nothing was compiled; the DT draft is untested.
