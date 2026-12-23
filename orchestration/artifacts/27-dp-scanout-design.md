# 27. DP scanout: feeding SST1 from DECON2 + DPP2 instead of BIST

Read-only design. Nothing was built or run; the phone was not contacted.

Sources: **P** `dp/ref/t2s/t2s_dp_probe.c`; **S** `dp/ref/t2s/scanout.c` (a patch file, line numbers are file lines); **N** `dp/ref/t2s/DP_OUT.md`; **DTS** `t2s-mainline-linux@46e6a90 kernel/dts/exynos2100-t2s-firstlight-v113.dts`; **PATCH** same repo `kernel/patches/0100-t2s-intree.patch` (clone in the session scratchpad `t2s-clone/`); **V** vendor `dpu.dtsi` (scratchpad `vendor-dpu-dl/`); **R** vendor `regs-decon.h` (scratchpad `gs101cmp/x2100/`); **O** `src/wt-extdisp@3de0e3647`.

"Quoted" means the source says it. **Inference** marks my own conclusion.

## Recommendation

Do A (debug module scans out one buffer) as the proof, then B (small out-of-tree KMS driver, shmem GEM with a shadow copy). Do not do C.

The first picture needs no memory allocation, DT change or new boot image: point DPP2 at the **live panel framebuffer** `0xfa000000` and show a 1440x1080 crop of the phone's console, centred on the 1920x1080 monitor.

## 1. What t2s does for scanout

**Blocks.** DECON2 `0x19f02000`, shared window bank `0x19f10000`, DECON_SUB `0x19f20000`, DECON2 wincon `0x19f50000`, DPP2 DMA `0x19cb2000`, DPP2 `0x19cd2000` (DTS displayport node about 2677-2710; P:3032-3121).

**Sequence** (`t2s_dp_video_start`, P:2723-2766):
1. Type-C mux, release PHY isolation, combo PHY, LCPLL check, link training (P:2730-2740). We have this in `p3s_dp`.
2. Route (P:2473-2483): `DECON2+0x200 = 0x8` (NOCOMP_DPIF); `DECON_SUB+0xc000` bits 2:0 = 2. The vendor does the same in `decon_reg.c:550-562`; `DPIF_OFFSET(i) = 0xA000 + 0x1000*i` (R:587).
3. SST1 video config for a fixed 1080p60 (P:1991-2060): timing `0x5414-0x5430`, M/N `0x5044-0x5050`, TU `0x5080-0x5104`, `0x5408`, `VIDEO_MODE`=0, stream enable `0x2010`, video enable `0x5404`. No BIST bit is set.
4. `SST1_LH_PWR_ON` (`0x1c` bit 4), poll bit 5 (P:2746-2755).
5. `t2s_dp_decon2_setup` (P:2178-2460):
   - stop DECON2, wait for run off and shadow idle, `GLOBAL_CON` SRESET;
   - reset DPP2 DMA (`+0x00` bit 8) and DPP2 (`0x19cd2004` bit 0);
   - write a register table captured from Android DeX to DECON2 (table from P:1447);
   - clear video/command and 10 bpc bits, `TRIG_CON` bit 0;
   - write the DPP2 DMA table (from P:1510): `RDMA_IN_CTRL_0 = 0xff400400` (format 4, XRGB; AFBC off), `SRC_SIZE` 0x10, `IMG_SIZE` 0x18, base 0x40/0x44 and copies at +0x400;
   - write nine DPP2 regs, window 0 position/blend, wincon `0x21` (CHMAP 2, enabled), other entries `0x70`;
   - request window shadow update, `DECON_EN|EN_F`, `SHD_REG_UP_REQ` global, wait for RUN.

**Per-flip path** (`t2s_dp_ext_set_fb`, P:3291-3313): write only the shadow base `DPP2+0x440/0x444`, the shadow `SRC_SIZE` width `+0x410` (pitch / 4, since there is no pitch register), then `SHD_REG_UP_REQ` bit 0. Quoted: writing the current registers with the all-window latch stalled the DPP2 refetch after about 256-540 lines. Zero-copy flips later must follow this.

**Owner maps.** DECON `0x100-0x120` are named `RSC_STATUS_*` (R:213-290): one 4-bit entry per DMA channel (`0x100`), window (`0x108`, `0x10c`), DSC and SRAM, holding the owning DECON id, 7 meaning free. The encoding is **inferred** from t2s's two tables: DECON0 has 0 at channel 1 and window 2; DECON2 (DeX) has 2 at channels 2 and 7 and windows 0 and 1. t2s writes them; we should only read them.

**Pixel clock.** t2s programs no PLL or CMU mux. It writes `stream_clk = 148142` into SST1 M/N and says this matches a measured DECON2 rate set by the bootloader's CMU (P:2007-2020), with its own note that this "may be unnecessary" (N, 2026-12-09). It found no independent proof of the clock source. See section 4.

**Power and clocks.** No CCF clocks; the DT has a fixed-clock stand-in for DP. Domains are woken with SMC `0x82000410` plus S2MPU restore HVCs at `subsys_initcall` (PATCH 122260-122335). DPU QCH writes were removed from setup because they correlated with WiFi firmware death (P, comment before "Stop").

**Memory.** A physical address in a `no-map` carveout at `0xfa000000`, 96 MiB (DTS `fb_scanout`). DPP2 has no `iommus` in the vendor DT, and programming a SysMMU IOVA read garbage (P:2262-2268). Test fb at carveout + 32 MiB (P about 2214-2232).

**S2MPU / SysMMU.** It asks the hypervisor to open DP, DPUF0 SysMMU and `0xfa000000+64 MiB` windows for "DPU" (PATCH 122142-122180). Its DP_OUT notes `SET_S2MPU "DPU"` returned `0x702` (LK had left the window open). SysMMU reads panicked with SEA, so setup never touches them (P, comment at "Init core"). `t2s_dp_sysmmu_bypass` is defined (P:2104) and never called.

**Userspace.** A custom DRM driver, not fbdev. Internal panel: `drm_simple_display_pipe` + GEM DMA (S:675-700). External: a second, hand-made CRTC, primary plane, encoder and DisplayPort connector (S:994-1100). The modeset is deferred 3 s to a work item (S:785-805). Vblank is a 16 ms hrtimer with a counter (S:744-750), because the simple pipe has no `get_vblank_counter` and commits timed out (N, "vblank root cause"). Used with GNOME/mutter, software-rendered, about 15-20 fps on window drag; changing the primary display hangs the kernel (N, "live flips work"). The disable path is therefore **not proven**.

**Hard-coded to their device or to DeX:**
- 1920x1080 only (P:1991-2004; S:778), stream clock 148142, internal panel 1080x2400 and its DSC PPS/DCS (S).
- Window 0 and DPP2, chosen because their bootloader uses window 2 / DMA1.
- Carveout offsets and size; register tables captured from one DeX session.
- MUIC coupling (`t2s_muic_dp_connected`), weak symbols between the two drivers, the s2mpu initcall.
- EDID cut to block 0, or a CVT fallback (S:936-985).

## 2. Options, ranked

### Common facts for p3s

| Item | State in our tree | Note |
|---|---|---|
| `pd_dpub`, `pd_dpuf0`, `pd_dpuf1` | present, held by simpledrm (O `exynos2100-p3s.dts:33-39`; dtsi 1335-1354) | No SMC wake needed while simpledrm holds them (**inference**) |
| DECON aclk, DPUF0 DMA/DPP/C2SERV/APB clocks | `clk-exynos2100.c` has CMU_DPUB and CMU_DPUF0; same holder | Covers DPP2 (**inference**: the gates are per block, not per channel) |
| DP link/PHY clocks | `p3s_dp` `gates`/`clk` commands, proven by stage B | |
| DECON2 pixel clock | no divider found in vendor CMU_DPUB cal files | Source unknown, section 4 |
| SysMMU | `CONFIG_EXYNOS_IOMMU` off | Use physical addresses. **Never touch** `0x19d00000/0x19d10000` |
| S2MPU / EL2 | no driver of ours; the stock EL2 stays resident (artifact 23 line 96) | DPU reads of `0xfa000000` work (the panel). Elsewhere unproven (artifact 21 line 146) |
| CMA / contig alloc | `CONFIG_CMA` off; `MAX_ORDER` 10, so `alloc_pages` tops out at 4 MiB | A full 1080p buffer (8,294,400 B) needs a reservation or a rebuild |
| DRM helpers (`build/v103-extdisp/.config`) | KMS and GEM SHMEM built in; GEM DMA helper not present | B with shmem should build as a module. That config may not be the running watchdog build; check `/proc/config.gz` (the `MAX_ORDER` and CMA rows come from it too) |
| `drivers/gpu/drm/exynos` | `exynos7_drm_decon.c`, `exynos5433_drm_decon.c` | Different register generations (**inference**); not reusable for DECON2 |
| `drivers/gpu/drm/sysfb` | `drm_sysfb_modeset.c`, `simpledrm.c` | Good model for shadow-plane copy to a fixed buffer |

**What catches a hang.** A bus stall from an unpowered, unclocked or protected block may not be recoverable in software; the hardware watchdog is the backstop (artifact 25 line 89). Load it and confirm pstore before every phone step. Whether ramoops survives reset is unknown (line 90).

### A (rank 1 as proof): extend `p3s_dp` to program DECON2 + DPP2
- Registers: section 1 steps 2-5. No DT or boot image change.
- Memory: the splash itself for the first test (read-only for DMA, already proven readable).
- Effort: about 250-350 lines (estimate). One implementer slice.
- Can hang: a read of DECON2/DPIF/DPP2 if unclocked; a soft reset or shadow update hitting the panel's window or channel; a bad DMA address.
- Gives no userspace output.

### B (rank 2 as proof, the goal): small KMS driver owning DECON2 + DP
- One CRTC, primary plane and DisplayPort connector with EDID; XRGB8888; 1920x1080 only at first.
- GEM SHMEM + shadow copy into one fixed contiguous buffer (simpledrm style). **No `drm_vblank_init`**, so the atomic helpers complete flips themselves. This avoids t2s's frozen-counter and hrtimer bugs. Tearing is possible.
- Why not GEM DMA first: needs a helper we may not have built, a larger pool, and DMA from arbitrary buffers.
- Cost: copying 8 MiB per frame on the CPU. Speed from Panfrost-imported buffers is unmeasured; reads from write-combined memory may be slow (**inference**). Later: zero-copy from a pool.
- Memory: a `no-map` reservation, proposed `0xfb200000`-`0xfeffffff`. Artifact 21 line 147 says nothing is reserved between the splash and `0xff000000`; re-check `/proc/iomem` and the DTS first. Needs a new boot image.
- niri: our config already uses `render-drm-device` on Panfrost (artifact 22). Mesa's pipe loader falls back to `kmsro` for an unknown KMS driver name (scratchpad `mesa/p.c:182-184`), so the driver's `.name` is free. niri falls back to the primary GPU renderer for a device where it cannot start its own (scratchpad `niri/n/src/backend/tty.rs:854-861`). Whether niri + patched Mesa actually drives this second card is **untested**; the Mesa build was not finished.
- Effort: about 600-900 lines including DP code moved from `p3s_dp` (estimate).
- Can hang: everything in A, plus teardown/replug.

### C (rank 3): port the gs101 DECON driver
- Gives the exynosdrm framework only. Quoted, artifact 21 line 225: the driver "adopts an already-running DECON and refuses an unconfigured one", and DP "still needs T's DECON2/DPP2 init, DP controller/PHY, S2MPU windows and a second CRTC".
- It also replaces simpledrm, putting the working panel at risk; needs a kernel rebuild and IOMMU/CMA decisions.
- Worth doing later for the internal panel, not for DP.

## 3. Slices

Each is at most about 60 implementer tool calls. The lead runs the phone steps. All register writes go through `p3s_dp`'s logged `wr()` with undo entries for `restore`.

### Slice 1: first non-BIST picture (module only)
Files: `dp/p3s_dp/p3s_dp.c`.

One build covers every outcome: `decon fb` takes window, channel, format code and stream kHz as arguments (defaults: window 0, channel 2, format 4, 148500). DPP2 addresses below become `0x19cb0000 + 0x1000*ch` and `0x19cd0000 + 0x1000*ch`; wincon is `(ch << 4) | 1` at `0x19f50000 + 0x1000*win`.

**1a. `recon2` command, reads only.** Print each address before reading it:
- first DECON0's owner maps `0x19f00100`, `0x19f00108`, `0x19f0010c` (that page is live, the panel uses it); they give the panel's channel and window directly;
- wincon and start/end of the panel's window (`0x19f30000 + 0x1000*n`, `0x19f1000c/10 + 0x1000*n`);
- `+0x0, 0x8, 0x10, 0x14, 0x18, 0x40` of the panel's DMA channel, then of channel 2;
- `GLOBAL_CON` of DECON2 (`0x19f02020`) and `0x19f2c000` (DPIF_SEL2).

Do not read SysMMUs, DPUF1 (`0x1aeb....`) or other DPP banks.

**Gate (arguments, not a rebuild):** the panel channel should have base `0xfa000000` and `SRC_SIZE 0x0c8005a0`. Use a window and a channel that the owner maps show as free or DECON2's (window 0 and channel 2 as t2s, else window 4). Pass the X variant of the panel channel's format code (`ctrl0` bits 13:8).

**1b. `decon bg` command.** After `train`: route, SST1 video config reusing `cmd_bist` without any BIST or `STRM_VALID_FORCE|CTRL` bit, `LH_PWR_ON`, DECON2 init with **no window enabled**, background colour in `BLD_BG_IMG_COLOR_0/1_PRI` (`0x19f02224/228`, R:333-341), start.
**Check:** solid colour on the monitor; DECON2 frame count advancing; DPCD 0x205 bit 0 = 1. That DECON2 runs with zero windows is **inference**; if it does not, go straight to 1c.

**1c. `decon fb` command.** Add the DPP and the window: base `0xfa000000`, `SRC_SIZE = 3200<<16 | 1440`, offset 0, `IMG_SIZE = 1080<<16 | 1440` (same size in DPP2 `0x3c/0x13c`), window from x=240,y=0 to x=1679,y=1079, AFBC off.
- **Only** DPP `+0x10/0x18` and their `+0x400` copies, DPP `0x3c/0x13c` and the window start/end are 1440 wide. DECON2 `0x220` and `0x290` must stay 1920x1080 (`0x04380780`) to match the SST1 timing. t2s's loops patch that constant in several tables, so do not copy them.
- Leave out of the DECON2 table `0x100-0x120` (owner maps) and `0x570` (`DBG_INFO_OF_CNT0(2)`, R:136).
**Check:** the top part (1080 of 3200 lines) of the phone console appears centred with black bars, changes live when text prints (`echo hi > /dev/tty0`), and a line printed in red (`printf '\033[31mRED\033[0m\n' > /dev/tty0`) looks red, not blue. The phone panel is unaffected. Print frame count twice 10 s apart, `SST1 0x5020-0x5028`, `0x5054`, DECON2 `0x2b0`, DPP2 `0x04/0x740` (P:2546-2590).

**`restore`:** clear `EN|EN_F`, global shadow request, bounded wait for RUN=0, then `video_stop`, then restore `DPIF_SEL`. If the wait times out, report it and leave the rest alone.

Read `status`/`recon2` after each step; do not chain steps on the first run.

### Slice 2: clock rate, teardown and memory outside the splash
- Measure fps from the frame counter over 60 s; compare with 60.000 at 148500. Check FIFO underflow bits.
- Run `decon fb` / `decon off` 10 times without reboot.
- `decon ram`: a test pattern in an `alloc_pages(GFP_DMA32, 10)` 4 MiB block (1024x1024 window), cache cleaned with the DMA API, same physical-address programming.
Before that, with no allocation: point the DPP (it only reads) at `0xfb200000`, the start of the range proposed for slice 3, using a 1440x1080 window. Only the 18.4 MB splash is proven DPU-readable.
**Check:** memory noise or old content from `0xfb200000` without a DPP error means the range is readable; do this before building a boot image around it.
**Check for `decon ram`:** pattern visible means DPU can read ordinary RAM (simplifies B and later zero-copy). Black, garbage, DPP deadlock or a reset means it cannot: B must use only the reservation. This step is the most likely to reset the phone, so run it last.

### Slice 3: reserved scanout buffer
DTS `no-map` node plus a `p3s_dp` consumer node, new boot image (lead flashes).
**Check:** `/proc/iomem` shows the reservation; `decon fill` shows full-screen 1920x1080 quadrants in the right colours and geometry.

### Slice 4: KMS driver skeleton
New `dp/p3s_dpkms/` module; DP and DECON2 code moved or exported from `p3s_dp`; bring-up still triggered by debugfs; EDID from the existing read (both blocks).
**Check:** `modetest -c` shows a connected DP connector with 1920x1080; `modetest -s` shows its pattern on the monitor and returns; page flips complete without "commit wait timed out".

### Slice 5: automatic bring-up and disable
Orientation and alt-mode state from the max77705 state, train + DECON2 on atomic enable, clean disable.
**Check:** 10 enable/disable cycles, one replug, no hang.

### Slice 6: niri
After the Mesa build of artifact 22 finishes. Keep the panel primary.
**Check:** `niri msg outputs` lists both; a window moved to the DP output renders with `render-drm-device` = renderD128; record frame rate and CPU load.

## 4. Open questions

1. **What clocks DECON2's pixels for DP?** t2s's 148142 is 0.24% low, close to the average of a 0.5% down-spread (0.25%), which would suggest a link-derived clock with SSC on (**inference**; a grep of P finds no SSC enable, which does not settle the reset default). Our `ssc=0` would then give 148500. t2s says a bootloader CMU rate and measured 148142 kHz. BIST works with no DECON at all, and `MVID_MASTER`/`NVID_MASTER` look like a generator from the link clock, so it may be DP-derived (**inference**). Slice 2 measures it.
2. **Can DPU DMA read DRAM outside `0xfa000000`, and does the answer differ for DPP2 and the panel channel?** Slice 2. Sharing one S2MPU domain is **inference**.
3. **Which window and channel does the p3s bootloader use?** Unmeasured; slice 1a.
4. **Owner map encoding.** Window ids look global (one shared bank in V, one map in `RSC_STATUS_2/3`). The value encoding is **inference**; 1a confirms it against the panel's known channel.
5. t2s writes wincon at `+0x800` and `+0x1800` as well; R defines windows at `0x1000` stride. Meaning unknown; start with the `+0x1000*n` entry only. The same applies to the `+0x800` copies in the window table. R names window `0x0` SECURE_CON, `0x4/0x8` FUNC_CON_0/1, `0x0c/0x10` start/end; I found no names for `0x40/0x44`.
6. Which entries of the Android DECON2/DPP2 tables are necessary, and which depend on 1920x1080 or DeX (DECON2 `0x400-0x650`, which I did not map to names; DPP2 `0x70/0x100`)?
7. Format code: t2s uses 4 for XRGB8888; its red/blue test pattern does not show an R/B swap reliably. The Google table uses 7 (artifact 21 row 26). Slice 1's red line settles it.
8. DECON2 interrupt numbers for p3s (only needed for real vblank).
9. Does stock EL2 enforce anything on DECON2/DPIF writes under our boot? t2s ran with extra S2MPU calls; we run without.
10. niri with a second shmem-only KMS device and Panfrost rendering: untested.
