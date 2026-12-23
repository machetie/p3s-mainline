# 52. One KMS driver for the phone panel and DisplayPort (design)

2026-12-23. Source and log reading only. Nothing built or run; the phone was not contacted. Plan: `plans/panel-kms.md`.

Labels: **V** verified (read in source or in a log captured on p3s), **I** inferred, **A** assumed.

Short names: `GD`/`GP` = `gs101_drm_decon.c`/`gs101_drm_dpp.c` in
`denialwm/linux-perpetua@6aadb3824a35:drivers/gpu/drm/exynos/` (https://github.com/denialwm/linux-perpetua/tree/6aadb3824a35/drivers/gpu/drm/exynos).
`R` = vendor `cal_2100/regs-decon.h` (exy2100 `lineage-23.2`). `LOG` = `dp/results/live-dmesg-1.log`. `A21` = artifact 21.

## Verdict

**Feasible.** The panel half is small: four DPP registers and one DECON register per flip, plus an interrupt. Three of the
open risks of A21 are now answered from p3s logs (window, channel, command mode). The DPU has read ordinary RAM (CMA),
though on the DP channel, not the panel channel.

**Biggest unknown:** does a DPP1/DECON0 base-address flip from CMA work on p3s? No DECON0 flip has ever run here, and our
only DECON2 flip test left the picture wrapped (`35-dpkms-decon2.md`, "The flip path is not used"). Plan slice 3 settles it
with simpledrm still in place.

**Changes to earlier decisions**
- A21 section 5 proposed carrying the gs101 files into in-tree `exynosdrm`. Instead: **port its register sequence into
  `dp/p3s_dpkms` as a second pipe on plain DRM helpers.** `GD`/`GP` depend on the exynosdrm core; our DP side is an
  out-of-tree module; and a module loaded by hand keeps simpledrm as the fallback on every boot.
- DP vblank is no longer to be written: `51-s10e-vblank.md` added it to `p3s_dpkms` (built, not run). The panel work builds
  on that source. `dp/` was being edited by other workers on 2026-12-23; re-read it before changing it.

## 1. How the gs101 takeover driver works

| Topic | Behaviour | Evidence | Label |
|---|---|---|---|
| Inherits | A configured, running DECON0 with one window on DPP0, DSC and DSI running, panel on, trigger masked. Refuses an unconfigured DECON | `GD` header comment lines 4-15; `gs101_decon_find_window` | V |
| Discovery | Scans 6 windows for `WIN_EN && CHMAP==0`; size from `WIN_START/END_POSITION`. Only mode = that size | `GD` find_window, mode_valid | V |
| Per flip, DPP | `RDMA_IN_CTRL_0` (0x08) format bits 13:8; `SRC_SIZE` (0x10) = height, pitch/4; `SRC_OFFSET` (0x14); `IMG_SIZE` (0x18); `BASEADDR_Y8` (0x40). Everything else is kept as found | `GP` `gs101_dpp_update` | V |
| Per flip, DECON | `SHD_REG_UP_REQ` (0x50) = GLOBAL, CMP, WIN[5:0]; then `TRIG_CON` (0x30): clear `HW_TRIG_MASK_DECON`, set `HW_TRIG_EN`. No latch read-back | `GD` `gs101_decon_start`, atomic_flush | V |
| Vblank | One IRQ, **frame done** (`INT_EN` 0x60 = bit0, bit13; `INT_PEND` 0x70 W1C) calls `drm_crtc_handle_vblank`. No TE interrupt: DECON's hardware trigger starts a transfer on each panel TE | `GD` irq, enable_vblank, header | V |
| Blank | CRTC disable only masks the trigger (panel keeps last frame). Plane disable scans a black buffer of boot size | `GD` atomic_disable; `GP` `gs101_dpp_disable` | V |
| Panel off, brightness | Not in DECON/DPP. A separate `drm_panel` driver through the gs101 DSI host | `A21` section 1 (read at `40fbc179`, not re-read) | V (older commit) |
| Never touches | DSC, DECON timing/size, window geometry and blending, clocks' rates (gs101 match data), PHY, DPP bank registers (only reads version) | `GD`, `GP` whole files | V |

Do **not** copy: the `WIN_ALL` shadow request (the window bank is shared with DECON2, and all-window latching stalled a DPP
refetch in t2s's DP work, `27-dp-scanout-design.md` line 33), the `TRIG_CON` write on flush (our backlight driver masks that
bit around DCS sends), and event completion without a latch check.

## 2. Registers: gs101 vs Exynos 2100

Bases on p3s: DECON0 main `0x19f00000`, window `0x19f10000`, wincon `0x19f30000`; DECON2 main `0x19f02000`, wincon
`0x19f50000`; DPP DMA `0x19cb0000 + 0x1000*ch` (`dp/p3s_dp/p3s_dp.c`, the `DECON0_BASE` to `DPP_BASE` defines; `R`; A21 section 2).

| Register | gs101 | 2100 | Proof on 2100 hardware | Status |
|---|---|---|---|---|
| `GLOBAL_CON` 0x20 (EN_F 0, EN 1, RUN 4, CMD mode 8) | 0x20 | 0x20 | p3s DECON0 reads `0x133` (`LOG:155`) | **matches, V** |
| `TRIG_CON` 0x30 (EN 0, MASK 4) | same | same | p3s `0x3070 -> 0x3061` (`LOG:155`) | **matches, V** (we never write it) |
| `HW_TE_CNT` 0x38 | unused | 0x38 | `exynos_dsim_bl.c:98` reads it | V source |
| `SHD_REG_UP_REQ` 0x50, GLOBAL 31, CMP 20 | same | same | p3s_dp writes it on DECON2 | **matches** |
| window bits in it | `GENMASK(5,0)` | 16 windows, `0xFFFF` | `R:155-161`; vendor `decon_reg_update_req_window` uses `WIN(n)` | **differs**: write `BIT(2)` only |
| `INT_EN` 0x60 (0, 12 frame start, 13 frame done) | same | same (`R:163-170`) | never seen to raise an IRQ on p3s | offset matches, **behaviour unknown** |
| `INT_PEND` 0x70 W1C | same | same | t2s frame-start/done handlers | matches, I for p3s |
| `WIN_START/END` win+0x1000n+0x0C/0x10 | same | same | p3s_dp writes them on DECON2 | matches |
| `DECON_CON_WIN` wincon+0x1000n: EN 0, CHMAP | bits 6:4 | bits 7:4 | p3s: window 2 = `0x11` (`LOG:1764`): enabled, channel 1 | **differs** (mask 0xF) |
| `RDMA_ENABLE` 0x00 (read only) | same | same | p3s_dp | matches |
| `RDMA_IN_CTRL_0` 0x08, format 13:8 | same | same | p3s DP picture with code 4; panel channel value **not read** | layout matches, panel value unknown |
| `SRC_SIZE` 0x10, `SRC_OFFSET` 0x14, `IMG_SIZE` 0x18 | same | same | p3s_dp (DPP2), t2s (DPP1) | matches |
| `BASEADDR_Y8` 0x40; latched copy at +0x400 | 0x40; copy unused | 0x40; 0x440 | t2s flips DECON0 with 0x40 and reads 0x440 (`dp/ref/t2s/scanout.c`, `x2100_check_latch`) | matches; **p3s panel flip unknown** |
| `DPP_COM_VERSION`, DMA 0xF00 | read | do not read | t2s never touched them (A21 change 7) | skip |

Interrupts (GIC SPI): DECON0 frame start **250**, done 249; DECON2 frame start **256**, done 255 (vendor
`include/dt-bindings/interrupt-controller/exynos2100.h`, V; 249/250 exercised by t2s; none yet seen on p3s).

Panel state on p3s (from `LOG:1754-1788`, `p3s_dp` reading DECON0 owners and wincon): **window 2, DMA channel 1** both owned
by DECON0; all other wincon entries 0. Same as t2s.

## 3. Panel mode

**Command mode, TE-triggered. V:** `GLOBAL_CON` bit 8 set (`LOG:155`); `exynos_dsim_bl.c:354-357` refuses video mode;
`TRIG_CON` hardware trigger enabled and unmasked. 1440x3200, DSC (kept from the bootloader), size 71x158 mm (p3s DTS
`display_panel`). Refresh is probably 60 Hz (**I**, the backlight driver's timing comments); slice 1 measures it from
`HW_TE_CNT`.

Consequences:
- The panel holds its own image. DECON retransmits the current buffer on every TE while the trigger is unmasked (**I**:
  simpledrm's writes appear without any flip).
- DECON frame start happens at TE, and a new base is latched there. **Vblank = frame start (SPI 250)**, the flip event is sent
  only when `DMA+0x440` equals the new base; otherwise wait for the next one. No separate TE GPIO interrupt is needed.
- No TE means no frame start: a masked trigger (during each DCS send, briefly) delays a frame; a sleeping panel
  (`decon_te frozen`, `docs/p3s-display-blank-129.md:133`) stops vblank. So `drm_crtc_vblank_off` must precede panel sleep,
  and a timer must complete flips if userspace sleeps the panel through `bl_power` while the CRTC is active (same pattern as
  `decon2_watchdog` in `backend_decon2.c`).
- The DP side is video mode; it is unaffected.

## 4. Not losing the panel

| Risk | Guard |
|---|---|
| Read of an unclocked or unpowered block hangs | Probe only while simpledrm is bound (it holds the clocks and `pd_dpub/dpuf0/dpuf1`, DTS `framebuffer` node) |
| Releasing simpledrm powers the display path off; the bootloader state is gone until reboot | Attach all three domains and enable all six clocks **before** `aperture_remove_conflicting_devices(0xfa000000, 1440*3200*4, ...)` (exported, `drivers/video/aperture.c:302`) |
| Wrong flip write or bad address | Gate on window 2 = `0x11`, DPP1 base = `0xfa000000`, `SRC_SIZE` = `0x0c8005a0`; write one window bit; timed auto-restore in the probe |
| DPU cannot read the buffer (S2MPU) | DPP2 has scanned out CMA at `0xac500000` with a picture (`dp/results/phase-10restarts.dmesg:140`, artifact 40). Panel channel: **I** (same DPUF0) |
| Freed buffer still being scanned | Never release a fb before the latch check; on plane disable and on unload point DPP1 at the splash (`0xfa000000`, `no-map`, stays valid) |
| Backlight driver and DECON race on `TRIG_CON` | The KMS driver never writes `TRIG_CON`; `exynos_dsim_bl` stays its only writer |
| Vblank interrupt never fires or storms | Liveness check and storm cut-out as in `backend_decon2.c` |
| Black screen after takeover | Handover is **one way**: `rmmod` does not bring simpledrm back. The module is never autoloaded until the last slice; a reboot restores simpledrm. Watchdog armed first (a key-combo reset has failed on this phone before) |

Order: read-only dump, IRQ count, one timed flip (all with simpledrm bound), new boot image (simpledrm unchanged), then
takeover behind `panel=1`, then DPMS, then autoload.

## 5. One DRM device

- **Objects:** pipe 0 = primary plane, CRTC, DSI encoder, `DRM_MODE_CONNECTOR_DSI` (gives `DSI-1`), one fixed mode
  1440x3200@60, status always connected. Pipe 1 = today's DP pipe (`DP-1`). `drm_vblank_init(drm, 2)`. With vblank off on a
  CRTC, the existing `atomic_flush` sends the event at once, so a DP pipe without a working IRQ does not stall (**I**).
- **Module parameter `panel=0|1`,** default 0 = today's behaviour. Keep the driver name `p3s-dpkms` (scripts and
  `modetest -M` use it). Mesa is expected to pair this card with Panfrost through its `kmsro` fallback (**A**, artifact 45
  lists Denial GBM as the likely first failure).
- **Commit tail:** use `drm_atomic_helper_wait_for_flip_done`, not `wait_for_vblanks`, so the latch check really guards the
  old buffer.
- **Buffers:** the panel DMA needs contiguous, physical, below 4 GiB (no IOMMU). With `panel=1` the whole device uses GEM
  DMA (one GEM type per device), so DP framebuffers are contiguous too. Panfrost-allocated imports that are not contiguous are
  rejected; userspace must allocate scanout on the KMS card.
- **`DRM_GEM_DMA_HELPER`** has no prompt and is not selected in the merged5 config (<build-host>
  `build/v103-merged5-hs/.config`, no line, V). An out-of-tree module cannot turn it on: the next boot image needs a tiny
  Kconfig symbol that selects it.
- **CMA: 64 MiB is not enough.** Panel 1440x3200x4 = 18,432,000 B, three = 55,296,000; plus one 1080p = 8,294,400 gives
  63,590,400 of 67,108,864, leaving 3.4 MiB in an area UFS and USB also use. Not counted: fbdev console (18.4 MB), a DP swap
  chain (2 more x 8.3 MB), the DP fixed scanout buffer (8.3 MB). Realistic peak about 105 MiB. **Use 192 MiB**
  (`size = <0xc000000>`, same `alloc-ranges` 256 MiB window; block then starts near `0xa4000000`, DPU access there **I**).
- **Parking buffer:** reuse the freed splash at `0xfa000000` (cleared to black) instead of allocating a gs101-style black
  buffer.
- **DP copy cost (risk):** GEM DMA mappings are write-combined, so today's CPU damage copy would read uncached memory,
  possibly too slow at 1080p60 (**A**, measure). The fix is zero-copy DPP2 flips. The earlier wrap happened with t2s's own method (writing the `+0x440` copy, `decon_flip`,
  `27-dp-scanout-design.md` line 33), and t2s reports the current-register route stalling with an all-window latch. Which
  works with a single window bit is unknown: A/B them in debugfs (plan slice 9).
- **Clocks, domains, IRQ:** `p3s_dpkms`'s platform device has no OF node. The new boot image adds an inert node
  `samsung,exynos2100-p3s-display` (6 clocks, 3 power domains, IRQ 250, registers); with `panel=1` the module binds to it
  (`devm_clk_bulk_get_all_enabled`, domains held on as `simpledrm_device_attach_genpd()` does). Probe slices before that map IRQs with
  `irq_create_of_mapping()` as `backend_decon2.c` does.
- **Backlight:** nothing to link for Denial. With one connected internal connector and one backlight it pairs them
  (`denial@b6e73218:compositor/system-controls/src/system_controls/brightness.rs:601-672`, V). The driver only calls
  `backlight_device_get_by_name("s6e3had-backlight")` and `backlight_disable/enable` for DPMS. `exynos_dsim_bl` finds DECON
  through the `simple-framebuffer` DT node (`exynos_dsim_bl.c:1800-1818`): **keep that node.** Other desktops may want the
  backlight's parent to be the connector (**A**); not needed now.

## Not covered

Suspend, 120 Hz (needs the panel driver's calibration slices), cursor and overlay planes, FHD/HD panel modes, a real
`drm_panel` driver, hotplug changes on DP.
