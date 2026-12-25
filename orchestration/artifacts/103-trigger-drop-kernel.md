# 103. DECON0 TRIG_CON reverting to 0x3070: kernel-side investigation

2026-12-25. Read-only: mainline tree `src/wt-splash` (branch `boot-splash`) and saved logs. Phone not contacted.
Vendor source: see report 104. **No cause is proven.**

Paths are relative to the project root unless they start with `drivers/`, `arch/` or `p3s-rescue/` (then `src/wt-splash/`).
Logs (saved locally, not published): boot A `dmesg-splash2.log`, boot B `installed2.log`.
[V] = verified (file:line or log line), [I] = inferred.

## Main results

1. [V] Boot B's first drop is logged BEFORE `clk: Disabling unused clocks` and `genpd: Disabling unused power domains`
   (`installed2.log:305` against `:314`, `:315`). [I] `installed2.log` is boot B: four drop lines (305, 329, 344, 428),
   matching the four times given. Its timestamps are journal receipt times; only the line order is used.
   So the unused clock / power domain sweep is not needed for a drop. It could still explain a later one.
2. [V] A "drop time" is only the time of the next draw. The check runs only in the plane's `atomic_update`
   (`drivers/gpu/drm/sysfb/simpledrm.c`, `simpledrm_rearm_exynos_decon`). Several detections follow a console write
   from init by under 1 ms: 0.635650 `init start` -> 0.636438; 0.727979 `gadget stage=bound:netdevs` -> 0.728887.
   `log()` writes to `/dev/console` (`p3s-rescue/initramfs/init:15-27`), and console=tty0 is last on the command line.
   Those lines are what drew; they are not evidence that init or the gadget caused the drop.
3. [I] The real window is "since the previous draw". In text mode the fbcon cursor blinks every 200 ms
   (`drivers/video/fbdev/core/fbcon.c:394-440, 829, 1175`), so the window is at most about 200 ms. It is not a known
   100 ms. After the splash starts it draws at 30 fps (`p3s-rescue/src/p3s-splash.c`, `FPS 30`) plus 50 ms deferred I/O
   (`drivers/gpu/drm/drm_fbdev_shmem.c:184`). When the first splash frame appeared is not logged.
4. [I] All drops fall between the first enable (0.337) and 1.26 s. With the splash drawing afterwards, later drops in
   that boot would have been noticed (up to the handover to the session).

## 1. What ran before each drop

| Drop | Logged just before (boot A, `dmesg-splash2.log`) | Source |
|---|---|---|
| A 0.636 / B 0.650 | 0.51 USB PHY probe; 0.57-0.58 S2MPS23 keys/RTC over ACPM; 0.599 max77705; 0.604 unused clk and genpd sweep; 0.607 /init; 0.61 regulatory.db | `drivers/clk/clk.c`, `drivers/pmdomain/core.c:1367-1387` |
| A 0.729 / B 0.736 | 0.648 ttyGS0 console; 0.650-0.657 configfs gadget links; 0.678 BT patch download starts; 0.724 gadget bound to UDC | `p3s-rescue/initramfs/init`, `p3s-gadget.sh` |
| A 1.220 / B 1.256 | UFS probe and SCSI scan 0.757-0.845, then nothing until the drop | [I] splash first frame and/or USB host configuring the gadget; neither is logged |
| B 0.550 (no A match) | `installed2.log:280-304`: ACPM mailbox channels, PMIC regulators, ACPM TMU, panfrost stub, PMIC reset reason, power key, USB PHY, max77705, ALS, cs35l41, RTC SMPL read | ACPM and I2C probes |

Common to both boots [V]: a drop around 0.55-0.65, one right after gadget bind (~0.73), one at ~1.2.
No single kernel message precedes all of them.

## 2. Who can touch the display block

**Writers of TRIG_CON** [V, source search]: simpledrm (probe unmask and re-arm), `exynos_dsim_bl`
(`drivers/video/backlight/exynos_dsim_bl.c:398-416`; sets/clears bit 4 and sets bit 0, never clears bit 0),
`p3s_dpkms` `panel_trigger_heal` (`dp/p3s_dpkms/panel.c:116-126`; only sets; loaded at about 5.4 s, after the last drop).
`p3s_dp` declares DECON0 read only (`dp/p3s_dp/p3s_dp.c:1688`; [I] comment trusted, writes not audited).
I found no code that writes the off value 0x3070.

**Backlight driver** [V]: probed at 0.3368, before the unmask; probe does not write TRIG_CON (`:1821-1906`). No
`HW_TRIG_EN cleared` warning in boot A.

**simpledrm / fbdev** [V]: the only DECON accesses are those above; CRTC and encoder use the generic sysfb helpers,
which do not know the DECON mapping. [I] A mode set, plane disable or blank from this driver cannot write it.
[I] A drawn frame by itself is not the cause: 30 fps splash drawing after 1.26 s caused no further drop.

**Power domains** [V]:
- DPU chain `pd_dpuf0/1 -> pd_dpub -> pd_hsi0` (`arch/arm64/boot/dts/exynos/exynos2100.dtsi:1475-1512`).
- `pd_hsi0` is `samsung,always-on`, so USB work cannot power-cycle the parent.
- simpledrm links all three DPU domains with `DL_FLAG_RPM_ACTIVE` (`simpledrm.c:517-565`; p3s dts `:40`).
- `pd_dpub`, `pd_dpuf0/1` have no `samsung,tzpc-addr`, so no TZPC SMC and no save/restore runs for them
  (`drivers/pmdomain/samsung/exynos-pm-domains.c`, `exynos_pd_tzpc_smc` returns early; CMU save is for pd_aud only).
- [I] A DPU power off/on is very unlikely: it would reset many registers, and the picture returns when only
  TRIG_CON is rewritten.

**Clocks** [V]:
- DT clocks of the framebuffer node are held by simpledrm (p3s dts `:34-39`). `dpub`/`dpuf0` infrastructure gates are
  `CLK_IS_CRITICAL` (`drivers/clk/samsung/clk-exynos2100.c:1346-1378, 1497+`).
- CMU probe rewrites the DPU Q-channel registers (ENABLE off, CLOCK_REQ on), `clk-exynos2100.c:2535-2620`. It runs
  before simpledrm probes [I], so before the first enable.
- Not every CMU_TOP DPU gate is critical (`:386-397`); the unused sweep may gate the unselected path.
- [I] Gating a clock normally keeps register values, and boot B drops before the sweep. Low.

**Sysmmu/iommu**: [I] no IOMMU is involved in the panel path (`dp/p3s_dpkms/panel.c` header). Not examined further.

**Runtime PM**: [V] backlight holds `pm_runtime_resume_and_get` for its lifetime. [I] No suspend of the DPU chain.

**Firmware (ACPM, EL3)**: [V] ACPM traffic runs in the early windows (PMIC, RTC, TMU). ACPM firmware itself can touch
hardware without any kernel write. Nothing in the tree shows it doing so to DECON. Unverified either way.

**cpuidle**: [V] the dtsi comment at `:154` says the c2 states stay disabled here; `exynos_pmu.exynos2100_c2` is off
until set at run time (`drivers/soc/samsung/exynos-pmu.c:481-486`).

**The register has hardware-driven bits** [V]: the earlier logger saw 0x10003061 for 8 ms, then 0x3061
(`dp/results/panel-trig-watch-2026-12-23.txt`). So DECON changes at least bit 28 of TRIG_CON by itself. This says
nothing yet about bits 0 and 4.

**Earlier observations**: drops after DECON2 stop (monitor unplug). Unload of the old driver alone did not reproduce it
(`dp/results/panel-s7-ladder-2026-12-23.md`, follow-up). [I] So a drop can also happen with no boot activity at all,
next to DECON2 register writes in the same DECON block. This fits H1 or H2 and not an "early boot only" cause.

## 3. Hypotheses, ranked (all unproven)

| # | Hypothesis | For | Against |
|---|---|---|---|
| H1 | DECON hardware clears HW_TRIG_EN and sets the mask itself on some internal or block-level event | no kernel writer found; hardware-driven bits exist; DECON2 stop case | value equals the bootloader's exactly; no mechanism identified |
| H2 | Non-Linux agent (ACPM/APM firmware or EL3) rewrites DECON state | exact bootloader value; invisible to source search; ACPM busy early | no evidence it touches DECON; DECON2 case has no obvious firmware call |
| H3 | A kernel write not found by the search (other mapping, module, block-wide write such as a DECON common/reset bit) | DECON2 case follows kernel register writes | boot drops happen before any display module is loaded |
| H4 | Clock or Q-channel transition | DPU Q-channels and TOP gates are handled by new code | boot B drop before the unused sweep; gating keeps values |
| H5 | Power-domain loss or block reset | none | picture resumes after one register; domains held, parent always-on |

## Experiments, cheapest and most telling first

E1. **1 ms poller in simpledrm (small build; decides timing, the key step).** After the unmask, an hrtimer reads only
TRIG_CON for 0-5 s and, on change, prints `ktime`, old, new, CPU, plus single reads of GLOBAL_CON (+0x20), INT_EN (+0x60),
HW_TE_CNT (+0x38). Log at warning level or read it from dmesg; do not write to tty0 from it. Also re-arm there, to
count drops independent of drawing. Boot with `initcall_debug` to name the initcall around each time.
Reading: change pinned to within 1 ms of an initcall or message, on several boots, points to a trigger; random times
with no kernel activity support H1/H2; GLOBAL_CON or INT_EN changing too means a wider rewrite or reset (H3/H5).

E2. **Command line only, no build**: `clk_ignore_unused pd_ignore_unused regulator_ignore_unused`, several boots, count
`TE trigger was off`. Drops unchanged refutes H4's sweep part (boot B already argues so).

E3. **Command line only**: `p3s.nosplash` (no boot animation; detection then relies on console draws and the cursor).
Tests whether the splash handover relates to the ~1.2 s drop. Few or no late drops is weak evidence, because detection
gets coarser; combine with E1.

E4. **Who wrote? (needs `CONFIG_TRACE_MMIO_ACCESS` rebuild)**: boot with `trace_event=rwmmio:rwmmio_write`, have E1
call `tracing_off()` at the first change, and look for a write to the DECON mappings (print their virtual addresses).
No write between two polls rules out kernel `writel`/`writel_relaxed` (not `__raw_writel`) and leaves H1/H2.
`CONFIG_FTRACE` appears only in `p3s_wakeup_debug.config`, so a config change is needed.

E5. **Run time, read-only**: with the panel up and `p3s-trigwatch` (or single reads of 0x19f00030) running, repeat one
action at a time: monitor unplug (DECON2 stop, the known reproducer), RTC read, regulator read. A drop on demand would
be the fastest route to the cause; then bisect the 120 restored register writes of the DECON2 stop.

E6. **Discriminate bits**: in E1, after a drop, compare the whole TRIG_CON word. Exactly 0x3070 every time suggests a
restore of a saved value (H2); variation in other bits suggests hardware (H1).

## Not checked

Vendor CAL (bit meanings of TRIG_CON, any auto-mask or save/restore logic); ACPM firmware behaviour; p3s_dp register
writes line by line; kernel configuration of the booted image (`.config` not read); `p3s-gadget.sh` and dwc3 paths
beyond their log lines; userspace after 2.3 s (no drops reported there).
