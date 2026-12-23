# 61. `merged6`: DSI panel connector, charge-current clamp, PL330, current display modules

2026-12-23. **Built and packed only. The phone was not contacted; nothing was flashed or booted.**

## Outputs
| File | sha256 |
|---|---|
| `out/boot-v103-merged6-hs.img` | `d2f755a53703c2f56e0177e84173da269261903ad2d67b1c9886d34408e722cb` |
| `out/modules-v103-merged6.tar.xz` (22 modules) | `46aa930a51f1660d2c0d114ee52ca42b3462c8e8953e3cc0f772e98d9ddd7f92` |
| `out/extmods-merged6/p3s_dp.ko` | `79230212bb89c9654c59377f8d2a6c2c84a8fca1b85b3a5e28a7194eab37dd18` |
| `out/extmods-merged6/p3s_dpkms.ko` | `00cc838a1aee05b98521cf052f7efe14d3e4ef555bbff5da4ae56d1b7670ecfc` |

All four are appended to `out/SHA256SUMS`.

## Source
Branch `merged6` from `07f5db54a` (merged5, `typec-water`), worktree `src/wt-merged6` on the laptop and <build-host>.
**The changes are uncommitted** in both worktrees (same diff, applied with `git apply`). `wt-water` and the merged5
outputs were not modified. `git diff | sha256sum` in either worktree:
`05898105c7a61a29e4a00883dafc6d70ae25776aeb6e151d701045bce0ca655e`.

## Changes
| File:line | Change |
|---|---|
| `drivers/gpu/drm/sysfb/simpledrm.c:630,714-716,874` | DSI if the framebuffer node has `samsung,dsi-panel`, else Unknown as before |
| `arch/arm64/boot/dts/exynos/exynos2100-p3s.dts:32` (framebuffer node) | `samsung,dsi-panel;` (the `-hs` DTS includes this file) |
| `include/linux/power/max77705_charger.h:135-136` | new `MAX77705_CURRENT_CHG_MAX` = 63 * 50000 = 3150000 uA |
| `drivers/power/supply/max77705_charger.c:471` | `CONSTANT_CHARGE_CURRENT` clamps to it instead of 3200000 |

Build script: `build/v103-merged6-hs/build-merged.sh` (<build-host>) = merged5's plus `--enable DMADEVICES --enable
PL330_DMA`, a `dmacfg` check, and the new directory and tarball names.

### Connector: artifact 58 is wrong
The DSI change was **not** in the merged5 source. `simpledrm.c:691-713` only reads the panel's size and orientation;
line 869-870 passed `DRM_MODE_CONNECTOR_Unknown`. No `CONNECTOR_DSI` in that file in any local `wt-*`,
`omnipha-linux` or `mainline-v7.3` tree. Artifact 58 (lines 80 and 138) should be corrected.

### TE trigger (documented, unchanged)
`simpledrm_unmask_exynos_decon()` runs once from `simpledrm_probe`, before `drm_dev_register`. It acts only with the
DT property `samsung,decon-trig = <hi lo offset>` (p3s: DECON0 `0x19f00000`, offset `0x30`). If `GLOBAL_CON` (0x20)
bit 1 is clear it warns and stops. Otherwise, if the trigger register has bit 4 (hardware trigger mask) set or bit 0
(hardware trigger enable) clear, it clears bit 4, sets bit 0 and logs `DECON0 TE trigger unmasked`; else it logs
`DECON0 TE trigger active`. So the panel keeps receiving the frames the bootloader's DECON setup sends.

### Charger
The wrap existed: 3200000 / 50000 = 64 in the 6-bit `CHG_CC_LIM` field, giving code 0. Only writes of 3200000 or more
were affected. Probe still writes no charge current and no default changed. The only writer found
(`staging/charge/p3s-charge`) uses 900000 and 2000000, so its behaviour does not change. The PD and input-current
code is untouched.

## Config diff versus merged5 (`scripts/diffconfig`, complete)
- Changed: `DMADEVICES n -> y`
- New, on: `PL330_DMA y`, `DMA_ENGINE y`, `DMA_OF y`
- New prompts made visible by `DMADEVICES`, all `n`: `ALTERA_MSGDMA AMBA_PL08X AMD_QDMA ARM_DMA350 ASYNC_TX_DMA
  DMADEVICES_DEBUG DMATEST DW_AXI_DMAC DW_DMAC DW_DMAC_PCI DW_EDMA FSL_EDMA FSL_QDMA INTEL_IDMA64 KS8842 MV_XOR_V2
  PLX_DMA QCOM_HIDMA QCOM_HIDMA_MGMT SF_PDMA SWITCHTEC_DMA XILINX_DMA XILINX_XDMA XILINX_ZYNQMP_DMA
  XILINX_ZYNQMP_DPDMA`

The decompiled built `-hs` DTB has no `pl330`, `arm,primecell`, `dmas`, `dma-controller` or `#dma-cells`, so PL330
binds to nothing and no DT change was needed.

## Build evidence
| Check | Result |
|---|---|
| Build (<build-host>, `-hs exynos2100-p3s-hs`, rc=0) | `BUILD_OK`, `EMBED_OK`, `KO_UNCHANGED`, `CONFIG/WD/IDLE/CMA/DMA_CONFIG_OK`, `KREL=7.3.0-p3s-rescue+` |
| Lines matching word `warning` | kernel 0; `p3s_dp`, `p3s_dpkms` with `W=1` 0. The changed kernel files were not built with `W=1` |
| `checkpatch.pl --strict --no-signoff` on the diff | 0 errors, 0 warnings, 0 checks |
| Built DTB | `samsung,dsi-panel` in the framebuffer node; DTB found byte for byte in `Image` |
| `System.map` | `pl330_probe` present |
| `avbtool verify_image` (as `boot.img`) | pass, NONE; size 67108864 |
| `unpack_bootimg` against merged5 | header arguments identical; kernel and ramdisk `cmp` equal to build outputs |
| Modules | same file list as merged5; **all 22 `.ko` byte-identical to merged5's** |
| vermagic (24 = 22 + 2 external) | `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` |
| `sha256sum -c SHA256SUMS` | all OK; earlier lines unchanged |

Display module sources: snapshot of laptop `dp/` in <build-host> `dp-merged6/` (`.c`, `.h`, `Kbuild`, `Makefile`), sha256
equal to `dp-merge2/`. Both `.ko` are byte-identical to `out/extmods-merge2/` (artifact 60). Build logs are in
`out/extmods-merged6/`.

## What must be installed together
- Image, `modules-v103-merged6.tar.xz` and `extmods-merged6/`. The image alone gives the three kernel changes.
- Release string and vermagic are unchanged and `MODVERSIONS` is off, so merged5 modules **would load**. The 22
  in-tree modules are the same bytes, so mixing them is harmless here.
- `extmods-merged6` is the `extmods-merge2` build (artifact 60). It differs from `extmods-merged5` by much more than
  one change: `p3s_dp.c`, `drv.c`, `backend_decon2.c` and `p3s_dpkms.h` all changed (80, 197, 256 and 23 differing
  lines, <build-host> `dp-merged5/` against `dp-merged6/`). Which `.ko` the phone has installed was not checked, so this can
  be a larger display change than the three kernel ones. To isolate a display fault, go back to the `.ko` files
  backed up from the phone (install step 3).

## Install (lead; not run)
As artifact 36 "Install", with these names. Rollback pair, on the laptop and the phone first:
`out/boot-v103-merged5-hs.img` and `out/modules-v103-merged5.tar.xz`.
1. Apply the userspace edits below for whichever desktop is in use, immediately before the reboot, keeping copies of
   the old files. Only the Denial edits work under both names; the plasma and niri ones are hard renames and **must be
   reverted on rollback to merged5** (else `p3s-plasma-run` exits with "no card").
2. Check sha256 on the phone; `dd if=/dev/disk/by-partlabel/boot of=/root/boot-before-merged6.img bs=4M`.
3. `cp -a /usr/lib/modules/7.3.0-p3s-rescue+ /root/modules-before-merged6`; `tar -C /usr -xf
   modules-v103-merged6.tar.xz`; back up the phone's current `p3s_dp.ko` and `p3s_dpkms.ko`, then copy the two new ones
   to their usual place; `depmod -a 7.3.0-p3s-rescue+`.
4. `dd if=boot-v103-merged6-hs.img of=/dev/disk/by-partlabel/boot bs=4M conv=fsync`; verify as artifact 36; reboot.

## Userspace that names `Unknown-1` (`staging/`, not edited)
The installed copies on the phone need the same edits.

| File:line | Edit |
|---|---|
| `denial/p3s-denial-run:22` | replace the `case` line with `brightness/p3s-denial-run.snippet` (picks DSI-1 or Unknown-1) |
| `denial/outputs.conf:1` | add `scale=DSI-1,3` beside `scale=Unknown-1,3` (also in the installed copy) |
| `plasma/p3s-plasma-run:78` | `connector_card DSI-1`, and the message text |
| `plasma/p3s-plasma-run:139` | `map_touch s6sy761 DSI-1` |
| `plasma/p3s-plasma-dock:87,88,95,99,104,105` | `output.Unknown-1.*` to `output.DSI-1.*` |
| `desktop/config.kdl:16` | `output "DSI-1"` |
| `desktop/config.kdl:108` | `map-to-output "DSI-1"` |
| `boot-niri/p3s-outputs:5` | `PHONE=DSI-1` |
| `desktop/README.md:86` | sed target `"DSI-1"` |
| `desktop/99-p3s-monitor-touch.rules:2` | comment only: `DSI-1` |

Not edits: `brightness/p3s-denial-run.snippet:2-3` (fallback by design), `brightness/outputs.conf.snippet` (already
correct), `brightness/TICKET-simpledrm-dsi.md` (history), `desktop/config.kdl:28` (matches "Unknown" in an unrelated
example). Saved per-output settings under `Unknown-1` may not carry over.

## On-phone checks
| Command | Expected |
|---|---|
| `ls /sys/class/drm` | `card*-DSI-1`, no `card*-Unknown-1` |
| `cat /sys/class/drm/card*-DSI-1/status` | `connected` |
| `dmesg \| grep 'DECON0 TE trigger'` | `unmasked` or `active`; phone picture keeps updating |
| Denial log; move the slider | `registered the kernel backlight provider outputs=1`; `/sys/class/backlight/s6e3had-backlight/brightness` follows |
| Drag the slider under GPU load, let the screen idle-dim | no `exynos-dsim-backlight` timeout in `dmesg` (ticket's note) |
| `grep . /sys/class/power_supply/*/constant_charge_current` | same as on merged5 |
| `ls /sys/class/dma; dmesg \| grep -iE 'pl330\|dma-pl330'` | both empty |
| Plug monitor, then `grep p3s-decon2-vblank /proc/interrupts` | artifact 60 table |

The clamp can be checked by writing 3200000 to `constant_charge_current` and reading 3150000, but that **really sets
3.15 A**. It is not needed; if done, restore the previous value at once.

## Risks
- Nothing has been booted.
- With the panel now paired, Denial writes the backlight itself (8 ms fade steps). This path gets exercised for the
  first time.
- `DMA_ENGINE=y` is new. Without any DMA controller in the DT, drivers should find no channel and behave as before
  (inferred, not run).
