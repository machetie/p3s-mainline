# 104. DECON hardware trigger: what the vendor code does, and why TRIG_CON may revert

Researched 2026-12-25, read-only. Phone not touched. **[V]** read in source; **[I]** inferred.

- `F` = https://github.com/FlopKernel-Series/flop_exynos2100_kernel/blob/dc17ad08a8/drivers/video/fbdev/exynos/dpu30 (Exynos 2100 downstream 5.4; custom fork, stock Samsung tree not compared)
- `G` = https://android.googlesource.com/kernel/google-modules/display/+/refs/heads/android-gs-raviole-5.10-android12-d1/samsung (gs101)
- `F/c/` = `F/cal_2100/`

## 0. Short answer

1. Vendor drivers change TRIG_CON only by read-modify-write of a few bits (EN, MASK; gs101 also TE select at init). The **2100** code masks with EN still set (`0x3071`) and never clears EN on a DSI HW-trigger DECON. **gs101** code masks with EN=0, MASK=1, which on these upper bits is exactly `0x3070`. [V]
2. No vendor evidence that TRIG_CON is shadowed or auto-cleared. Mask/unmask behaves as an immediate write. [I, strong]
3. `0x3070` = all three masks + polarity/active-value + EN off. It is either a gs101-style "mask" (by LK or other code) or the reset value. 2100 Linux never writes bits 5, 6, 12, 13, so those come from reset or LK. [I]
4. So the revert is either a reset/restore of that register, or a writer outside the 2100 Linux driver (gs101-style mask, or a whole-word write). A plain reset of all DECON0 conflicts with "rewriting only TRIG_CON recovers". **Cause not found in vendor code.**

## 1. Who writes TRIG_CON

Register: `0x0030`, one per DECON at `base + 0x1000*id` (DECON0 `0x19f00030`, DECON1 `0x19f01030`, DECON2 `0x19f02030`). [V `F/decon.h#L1499-L1562`]

| Function (`F/c/decon_reg.c`) | Write | When |
|---|---|---|
| `decon_reg_set_trigger` L1922-L1942 | HW mode, mask `EN\|MASK_DECON`: enable = EN=1, MASK=0; disable = **EN=1**, MASK=1. SW mode: mask `EN\|SW_TRIG_EN\|SW_TRIG_DET_EN` | all mask/unmask; no-op in video mode |
| `decon_reg_configure_trigger` L596-L603 | EN = 1 (HW) or 0 (SW) | only `id == 3` (L1745-L1750) |
| `decon_reg_init` L1706-L1786 | disable (masked, EN=1) | every enable and hibernation exit; also in the "already running by bootloader" branch L1716-L1722 |
| `decon_reg_start` L1788-L1823 | enable, **after** `direct_on`, DQE/CMP/GLOBAL update requests and the run-status wait | enable and every frame commit |
| `decon_reg_wait_update_done_and_mask` L1968- | wait `SHD_REG_UP_REQ == 0`, then disable | start of each commit; after first frame |
| `decon_reg_stop_perframe` L1399-, `decon_reg_stop_inst` L1435- | disable | every stop |
| `decon_reg_update_req_and_unmask` L1944- | GLOBAL request, then enable | helper |

Core callers (`F/decon_core.c`, `F/decon_dsi.c`):

- **Per frame** (`__decon_update_regs`, core ~L2300-L2430): wait+mask, program windows, `SHD_REG_UP_REQ` window bits, `decon_reg_start` (GLOBAL request then unmask). The update thread then waits vsync, vstatus and request-clear, then masks again unless `low_persistence` (core L3086-L3119). So the vendor keeps the trigger **masked between frames**. [V]
- **Hibernation**: `decon_enter_hiber` calls `decon_reg_stop(..., rst=true)`: mask, per-frame off, **SRESET** (`decon_reg_reset`). `decon_exit_hiber` calls `decon_reg_init` again (dsi L1447-L1580). The next commit unmasks. [V]
- **Recovery**: `dpu_hw_recovery_process` instant-stops and resets (dsi L1924-); re-init follows in the DSI recovery path. [V for stop/reset]
- **SW trigger** only: TE IRQ handler unmasks (dsi `decon_ext_irq_handler`). [V]
- **Self refresh**: fbdev driver has hibernation and doze, no separate PSR TRIG write found (grep of fetched files). gs101 `exynos_drm_decon.c` leaves hibernation through its enable path (~L956-L965). [V, limited]
- **Shadow update request**: `decon_reg_update_req_global` (L1685-L1688) writes only `SHD_REG_UP_REQ`; it never touches TRIG_CON. [V]

gs101 (`G/cal_9845/decon_reg.c`): `decon_reg_init_trigger` L629-L650 writes EN, TE select, MASK=1; `decon_reg_set_trigger` L1921-L1940 writes, under write mask `EN\|MASK`, unmask = EN only and mask = MASK only (**masked means EN=0**; differs from 2100). `decon_reg_start` L1768- unmasks after run status. `exynos_drm_decon.c` ~L1228-L1250 keeps it unmasked during DQE dimming. [V]

So a `0x3070` state is a normal "masked" state for gs101-style code, but not for 2100 code. That matters if the mainline port or any firmware was derived from gs101. [V]

## 2. Shadowing, hardware changes, sharing, bit decode

| Bit | Name (`F/c/regs-decon.h#L111-L129`) | 0x3061 | 0x3070 | 0x3071 | 0x10003061 |
|---|---|---|---|---|---|
| 0 | HW_TRIG_EN | 1 | 0 | 1 | 1 |
| 4 | HW_TRIG_MASK_DECON | 0 | 1 | 1 | 0 |
| 5, 6 | MASK_SLAVE0, SLAVE1 | 1 | 1 | 1 | 1 |
| 12 | HW_TRIG_EDGE_POLARITY | 1 | 1 | 1 | 1 |
| 13 | HW_TRIG_ACTIVE_VALUE | 1 | 1 | 1 | 1 |
| 28 | HW_SW_TRIG_HS_STATUS | 0 | 0 | 0 | 1 |

Others: 1 SW_TRIG_DET_EN, 2/3 timer enable/clear, 8 SW_TRIG_EN, 16-23 HW_TRIG_SKIP, 24-25 HW_TRIG_SEL (0 = DDI0). [V]
Bit 28 is a status bit that reads 1 while a transfer or trigger is in progress (from the name; our log shows it for under 10 ms, `dp/results/panel-trig-watch-2026-12-23.txt`). [I]

- **Shadowed/latched?** Vendor writes mask with no following update request, and unmask *after* the request, and depends on both taking effect. So writes are live, not latched by `SHD_REG_UP_REQ`. [I] Exynos 2100 dumps a software "psedu-SHADOW" copy of main offsets `0x20..0x2D8` (includes 0x30) taken after update-done (`F/c/decon_reg.c` L29-L33, L1979-L1988, L2288-L2293), which suggests the hardware shadow is not readable there; it does not show whether TRIG_CON has one. [V code, I meaning] gs101 dumps a `+0x800` window (`G` decon_reg.c L2175-L2177). [V]
- **Auto-clear / auto-mask after a frame?** No sign: the vendor masks by software after every frame, and a healthy trigger on mainline stays `0x3061` for long periods. [I]
- **Shared/mirrored between DECONs?** Separate address per DECON; DECON2 stop and SRESET use its own offset (`decon_reg_reset` L37-L70). The one shared write found is `CLOCK_CON` always through DECON0 (L192-L210). [V] Hardware mirroring: no evidence.
- **Secure world** has its own register, `TRIG_CON_SECURE` `0x003C` (mask bits 4-6, no EN). No write to it in the fetched kernel files. [V] So secure firmware is not expected to use `0x30`. [I]

## 3. Bootloader, firmware, hand-over

- LK/S-Boot source was not available or examined. Project evidence: it leaves `0x3070` with DECON running (`dp/results/panel-s7-ladder-phone-log-2026-12-23.txt:239`). On t2s LK leaves the trigger masked (`orchestration/artifacts/04-t2s-porting-map.md:58`). Nothing shows LK running after Linux entry; a secure monitor or ACPM write can be neither shown nor excluded. [I]
- Vendor hand-over when DECON is already running (`decon_reg_init` L1716-L1722 + `decon_reg_init_probe` L1336-L1397) [V]:
  1. `CLOCK_CON`: clear auto clock gating and QACTIVE masks (`decon_reg_set_clkgate_mode(0)`, L192-L200)
  2. SRAM enable, operation mode, blender background size, RGB order, data path, DSC init
  3. trigger disable (EN=1, MASK=1); return `-EBUSY`
- With `CONFIG_MCD_PANEL`, `decon_initial_display` then skips window setup and start (`goto decon_init_done`, core L5877-L5905); the first real commit starts DECON and unmasks. [V]
- Before that it selects the TE pinctrl state `hw_te_on`, takes BTS bandwidth and `pm_stay_awake` (core ~L5850-L5876). [V]
- `fb_handover` in `dsim_drv.c` only concerns reserved memory and is freed only in video mode (core L2502-L2510). Not relevant. [V]
- Steps mainline may skip: CLOCK_CON gating off and SRAM enable. Neither is known to reset TRIG_CON. [I]

## 4. Explanations for "back to exactly 0x3070"

| Explanation | Fit | Notes |
|---|---|---|
| Register (or its control sub-domain) reset or retention-restored by a clock/power transition | Best fit for the value [I] | `0x3070` is plausibly the reset value. A reset of all DECON0 would also lose GLOBAL_CON/windows, which contradicts recovery by TRIG_CON alone, unless those are restored or the reset is partial |
| Whole-word write by something outside Linux (LK leftover, secure/ACPM firmware) | Possible | No evidence either way |
| Old shadow bank reloaded at a later TE or update request | Weak | Vendor never needs a request for TRIG_CON; mainline writers would have to trigger the reload |
| Hardware auto-mask | Poor | Would set bit 4, not also clear EN |
| A gs101-style "mask" call (EN=0, MASK=1) somewhere | Fits the value exactly | 2100 vendor code cannot do it. Check the mainline tree and out-of-tree modules for a write of this form (other worker) |

**Would writing the trigger with a shadow update request make it permanent?** Nothing in vendor code suggests it. Harmless to try; the vendor's exact order is [V]:

```
wait SHD_REG_UP_REQ (0x50) == 0
TRIG_CON: EN=1, MASK=1                      (0x3071)
program windows/DPP
SHD_REG_UP_REQ |= window bits (0xFFFF)
GLOBAL_CON |= DECON_EN | DECON_EN_F
SHD_REG_UP_REQ |= DQE (bit 28), CMP (bit 20, DSC on), GLOBAL (bit 31)
wait GLOBAL_CON run status
TRIG_CON: EN=1, MASK=0                      (0x3061)
... frame ... wait SHD_REG_UP_REQ == 0, then TRIG_CON = 0x3071 again
```

The vendor relies on rewriting TRIG_CON at **every commit**, so a silent revert would be repaired on the next frame and never noticed (and every hibernation cycle rewrites it). This supports the fix already in place: assert EN=1/MASK=0 at each commit and on latch timeout. [I]

## 5. Suggested discriminating tests (not run)

1. When the drop is seen, also dump `CLOCK_CON`, `INT_EN` (0x60), `TRIG_TIMER` (0x34), `TRIG_CON_SECURE` (0x3C) and compare with their values just before: did anything else revert? [I]
2. Set a canary bit the revert would clear (for example bit 2 or a `HW_TRIG_SKIP` value of 0 plus `HW_TRIG_SEL` left alone; pick one with no visible effect, unverified) to tell a whole-word overwrite from an EN/MASK-only change.
3. Read the reset value: after an SRESET of an unused DECON (DECON1, `0x19f01030`) or at DECON2 before first use. A read of `0x3070` there confirms the reset-value reading. Reading a gated block can fault: watchdog first.

## 6. Gaps

- Stock Samsung tree not compared with the Flop fork. LK/S-Boot, BL31 and ACPM firmware not examined. No manual for TRIG_CON reset value or shadow behaviour.
- `decon_displayport.c`, `mcd_decon.c`, `win_update.c` were fetched and grepped only; no TRIG_CON writes found in them.
