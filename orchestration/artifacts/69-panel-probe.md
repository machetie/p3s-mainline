# 69. Panel KMS slice 1: read-only DECON0 / window 2 / DMA 1 probe

2026-12-23. **Built only. The phone was not contacted.** Labels: **V** verified (source or a p3s log), **I** inferred,
**A** assumed. `LOG` = `dp/results/live-dmesg-1.log`.

## Outputs
- Source: `dp/p3s_panel_probe/{p3s_panel_probe.c,Kbuild,Makefile}`
- `out/extmods-panelprobe/{p3s_panel_probe.ko,build-p3s_panel_probe.log,SHA256SUMS}`
- Plan updated: `plans/panel-kms.md` (slice 1 built; slices 2-3 concrete; new ticket K1 for CMA; stale parts of 4-6, 8).

Build (**V**): <build-host>, `src/wt-merged6` + `build/v103-merged6-hs`, `W=1`, no warnings; `checkpatch.pl --strict -f` 0/0/0;
vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, equal to `out/extmods-merged6/p3s_dp.ko`;
`grep` for `writel|iowrite|__raw_write|_toio|regmap_write` in the source: 0.

## What it reads (`/sys/kernel/debug/p3s_panel/`, mode 0400, listed in test order)
insmod reads and writes no register. Each read logs name and address first, maps 4 bytes, one `readl`, unmaps.
It returns `-ENODEV` unless `simple-framebuffer` is bound to `/chosen/framebuffer`.

| File | Register | Decode | Expected | Source of expectation |
|---|---|---|---|---|
| `global_con` | `0x19f00020` | en_f 0, en 1, run 4, cmd 8 | `0x133` | **V** `LOG:155` |
| `trig_con` | `0x19f00030` | trig_en 0, mask 4 | `0x3061`; `0x3071`/`0x3070` can occur briefly | **V** `LOG:155`, `LOG:444` |
| `hw_te_cnt` | `0x19f00038` | raw | changing | **I** |
| `te_rate` | `0x19f00038` twice, 1 s apart | delta | about 60 (or 120) | **I**, not in log |
| `shd_req` | `0x19f00050` | global 31, cmp 20, windows 15:0 | 0 (nothing pending) | **A** |
| `int_en` | `0x19f00060` | bit0, start 12, done 13 | unknown, record | not in log |
| `int_pend` | `0x19f00070` | same bits | unknown, record | not in log |
| `wincon2` | `0x19f32000` | enable 0, DMA channel 7:4 | `0x11` | **V** `LOG:1764` |
| `win2_start` | `0x19f1200c` | x 13:0, y 29:16 | `0` | **I** |
| `win2_end` | `0x19f12010` | same | `0x0c7f059f` | **I** (1440x3200) |
| `dma1_enable` | `0x19cb1000` | raw | record (DP channel read `0x40000000`, `LOG:1917`) | **I** |
| `dma1_in_ctrl_0` | `0x19cb1008` | format 13:8 | 0 (ARGB) or 4 (XRGB) | **I**, not in log |
| `dma1_src_size` | `0x19cb1010` | width, height | `0x0c8005a0` | **I** |
| `dma1_src_offset` | `0x19cb1014` | x, y | `0` | **I** |
| `dma1_img_size` | `0x19cb1018` | width, height | `0x0c8005a0` | **I** |
| `dma1_base` | `0x19cb1040` | splash or not | `0xfa000000` | **I** (bootloader fb address) |
| `dma1_latched_{in_ctrl_0,src_size,src_offset,img_size,base}` | `0x19cb1408, 1410, 1414, 1418, 1440` | same | equal to the current ones | **I** |
| `gate` | `global_con`, `wincon2`, `win2_end`, `dma1_src_size`, `dma1_base` | first mismatch | `GATE PASS` | plan slice 1 |

The window-2/channel-1 assignment itself is **V** (`LOG:1754-1788`). The only values the log holds are the three marked **V**.

Not read: DPP bank (`0x19cd....`), SysMMU, DPUF1, DECON2, owner maps, DECON0 `+0x00`. "DPP" in the ticket means here the
DPP channel's DMA registers; the plan and design exclude the DPP bank.

## Safety per block
Common (**V** in DTS): the framebuffer node lists `pd_dpub`, `pd_dpuf0`, `pd_dpuf1` and six clocks (DPUB DECON ACLK and
APB; DPUF0 DMA, DPP, C2SERV ACLK and DMA APB). simpledrm holds them while bound: it enables the node's clocks
(`simpledrm.c:325`) and attaches the domains with `DL_FLAG_RPM_ACTIVE` links (`:514-557`, called at `:659`), and merged6
has `COMMON_CLK`, `PM_GENERIC_DOMAINS`, `EXYNOS_PM_DOMAINS`, `DRM_SIMPLEDRM` set (**V** source and config; gate state not
measured on the phone). The module checks that binding under `device_lock` around every read, so it cannot unbind mid-read.
A blanked panel does not release them (**I**); test with the panel on anyway.

| Block | Why safe | Strength |
|---|---|---|
| DECON0 main `0x19f00000` | DPUB held; `exynos_dsim_bl` reads `0x20/0x30/0x38` in normal use (**V** source); `p3s_dp` read `0x100-0x10c` on p3s (**V** `LOG:1753-1758`) | proven for the block; `0x50/0x60/0x70` themselves never read on p3s (**I**) |
| wincon `0x19f30000` | DPUB held; all 16 entries read on p3s (**V** `LOG:1759-1790`) | proven for this exact register |
| window bank `0x19f10000` | DPUB held; `p3s_dp` read `0x19f10004` and wrote window 0 (**V** `LOG:1914`, `1958-1962`) | proven for the bank; window 2 offsets **I** |
| DPP DMA `0x19cb0000` | DPUF0 held; `p3s_dp` read channel 2, including `+0x400` copies (**V** `LOG:1916`, `1995-2004`) | channel 2: `+0x00..0x40`, `+0x410`, `+0x440` read (**V**). `+0x408` source only (`recon_channel`); `+0x414`, `+0x418` no precedent and not in the design table (plan lists them). Channel 1 **I** |

`p3s_dp`'s clock and gate writes are DP PHY clocks and `CMU_HSI0` (`0x10a00000`), none in DPUB/DPUF0 (**V** source), so those reads relied on the same simpledrm hold.
Residual risk: **A** that no other agent (firmware power saving) gates the DPU under simpledrm.

## On-phone test (lead), safest order
1. Watchdog armed, pstore working, `journalctl -k -f` over SSH, battery above 50 %, compositor stopped, panel on.
2. Check sha256 against `SHA256SUMS` and that the running kernel is merged6 (or matching vermagic). `insmod p3s_panel_probe.ko`.
3. `cat` the files one at a time, in the table's order (`D=/sys/kernel/debug/p3s_panel`); look at the screen and the log
   after each block: DECON0, then wincon2, window 2, DMA1 current, DMA1 latched. Do not `cat $D/*`.
   `dma1_latched_src_offset` and `dma1_latched_img_size` are the least proven: read them last, or skip them.
4. `cat $D/gate`.
5. `rmmod p3s_panel_probe`. Record format code and TE delta in the plan.
6. Plan's extra check: `mesa-g78-env /root/gfx/gbmprobe /dev/dri/<p3s-dpkms card>` (artifact 22) with `p3s_dpkms` loaded.

## Stop conditions
- Hang: recover by watchdog, read pstore; the last `read <name> at <addr>` line names the register. Do not retry it.
- The panel flickers, blanks or the console freezes (new log text on it is normal: `console=tty0`), or `exynos-dsim-backlight` timeouts appear: `rmmod`, report.
- `global_con` not `0x133` or `wincon2` not `0x11`: stop, do not read further, report.
- Any read returns `-ENODEV` (simpledrm not bound).
- `GATE FAIL`: report the field; do not start slice 2.
- `int_en` nonzero is not a stop, but record it: slice 2 saves and restores it.

## Where the plan was stale
- (a) `p3s_dpkms` vblank, gating, retry and stop order: slice 5 now says what to keep; `drm_vblank_init` is conditional.
- (b) merged6: build tree in the rules; slice 4 bases on merged6 (uncommitted diff), not `typec-water`; simpledrm owns
  `DSI-1`, so slices 6 and 8 identify the card by driver name and slice 6 has a proposed step reorder.
- (c) CMA still 64 MiB at `0xac000000`: the size change moved out of slice 4 into ticket K1.

## Deviations and findings
- Per-register files instead of the plan's `cmd dump` (ticket rule); plan text updated.
- New: since merged6 simpledrm takes `DSI-1`, so the later panel pipe would become `DSI-2` unless the aperture is removed
  before its connector is created (**V** that the ID counter is global; fix order in plan slice 6 is **I**).
- CMA: 192 MiB cannot sit at `0xac000000` inside today's `alloc-ranges`; expect `0xa4000000` (**I**). Ticket K1 in the plan.
