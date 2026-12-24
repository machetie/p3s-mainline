# 97. 120 Hz on the phone panel: vendor sequences and test plan

2026-12-23. Source reading only. Nothing built or run; neither the phone nor the build host was contacted.

Marks: **[V]** verified in a source read for this report, **[I]** inferred, **[A]** assumed.

Short names (vendor tree = `FlopKernel-Series/flop_exynos2100_kernel@dc17ad08a8`, https://github.com/FlopKernel-Series/flop_exynos2100_kernel/tree/dc17ad08a8):
`X/` = `drivers/video/fbdev/exynos/`; `P` = `X/panel/s6e3had/s6e3had_unbound3_a3_s0_panel.h`; `H` = `X/panel/s6e3had/s6e3had.c`; `HH` = `.../s6e3had.h`; `WU` = `X/dpu30/win_update.c`; `REG` = `X/dpu30/cal_2100/dsim_reg.c`;
`DTBO` = stock `dtbo.img` overlay 0, decompiled (`<scratchpad>/dtbo/o00_0_0.dts`, not durable);
`BL` = `src/wt-merged9/drivers/video/backlight/exynos_dsim_bl.c`.

## 0. Verdict

**Feasible without re-initialising DSIM/DECON/DSC at 1440x3200, but not by panel commands alone.** The vendor switches with panel commands plus live DSIM register writes (`0x34` underrun LP reference, `0x88` TE window), and raises its DPU clock (DISP) floor with the frame rate: about 317 MHz at 120 against 159 MHz at 60. **Whether the clock the bootloader left is high enough is unknown, and is the main open risk.** HS clock, PPS, DSC, DECON window and TE pin stay as they are. [V source; nothing tried on the phone]

**1080x2400 is not worth it now**: it needs new PPS/DSC state in both the panel and the SoC encoder (section 3.4).

## 1. Panel, driver IC, vendor driver

- DDI: Samsung **S6E3HAD**; panel table `unbound3_a3_s0`. DTBO `panel-name = "s6e3had_unbound3_a3_s0_default"` (line 10703, the only panel-name in that overlay). [V] Glass "AMB681XV01" per the comment at `BL:262`. [V that the comment says so]
- Vendor driver: `X/panel/s6e3had/` with the generic panel core in `X/panel/`, SoC side `X/dpu30/`. [V]
- DT: the `s6e3had_ddi` node in the base DTB (`vendor_boot`) is **superseded by the dtbo's** node (different path; the link is `panel-ddi-info`, `DTBO:10704`) [I]; use the dtbo values. DTBO: 1440x3200, `dsc_cnt 2`, `dsc_slice_num 2`, `dsc_slice_h 0x28`, 4 lanes, `timing,dsi-hs-clk 1462` (line 10537), modes at 120/96/60/48 Hz for each of three resolutions. [V] All 8 overlays carry the same three `dsim_freq_1443` mentions, so they are presumably identical here [I].
- **HS clock mismatch**: base DTB 1362 (`s.dts:13151`), DTBO default timing 1462, vendor dynamic-MIPI table's first entry 1443 (`DTBO:10565`), and the default FFC payload is the 1443 one (`P`, `UNBOUND3_A3_S0_FFC_DEFAULT`; `BL:1181`). What the bootloader actually set is **unknown**: read the PLL (step 0). None of this depends on refresh rate: there is one HS clock per panel, not per mode. [V]

## 2. Vendor command sequences

### 2.1 Flow
`dpu_set_panel_vrr` (`WU:1032`) -> `dpu_set_panel_display_mode`: panel commands first (`EXYNOS_PANEL_IOC_SET_DISPLAY_MODE` -> `PANEL_DISPLAY_MODE_SEQ`, `P:2441`), then wait DECON idle, then DSIM writes (`WU:815-890`). [V]

Panel sequence (`P:2441-2480`), for a rate change with the same resolution [V]:
1. `9F A5 A5` (level 1 on), `F0 5A 5A` (level 2 on). Level 3 (`FC`) is only used on resolution change.
2. Wait one vsync if NS<->HS changes (`H:2808`, 60NS<->120HS does).
3. `set_bl_param_seq` (`P:2332`): brightness block, section 5.
4. `set_fps_param_seq` (`P:2393`): table below.
5. `F7 0F` (latch).
6. `F0 A5 A5`, `9F 5A 5A`.

PPS, DSC, caset/paset, scaler are sent only if the resolution changed (`cond_is_panel_mres_updated`). No sleep, no display off, no other delay. [V]

### 2.2 `set_fps_param` packets, in order

Offset > 0 is sent as a preceding packet `B0 <ofs_hi> <ofs_lo> <reg>` (`X/dpu30/panels/common_mipi_lcd.c`, after line 357; 2-byte and pointing gpara enabled at `P:2942`). Packets of 2+ bytes are DCS long writes (0x39), 1 byte is DCS short (0x05) (same file, 343-357). [V]

"60 NS" = vendor native 60 Hz. "120 skip" = panel at 120 HS, TE at 60 (vendor mode "60hs"). "120" = 120 HS.

| # | reg @ offset | 60 NS | 120 skip | 120 | Source / gate |
|---|---|---|---|---|---|
|1| `BD` @0x06 | `00 04 00 00 01` | `00 2C 00 00 02` | `00 2C 14 00 01` | computed, `H:200-300,1232`, `P:646,912`; ID>=E2. **[I]** |
|2| `BD` @0x00 | `01` | `01` | `01` | `P:1113`; ID>=E2 |
|3| `BD` @0x17 | `40` | `40` | `40` | `P:1117`; ID>=E2 |
|4| `F2` @0x03 | `50` | `00` | `00` | `P:696` |
|5| `F2` @0x44 | `80` | `00` | `00` | `P:701` |
|6| `B9` @0x00 | `09` | `19` | `09` | `P:902` |
|7| `F2` @0x06 | `00 10` | `00 10` | `00 10` | VFP HS table |
|8| `F2` @0x0D | `00 10` | `00 10` | `00 10` | VFP NS table |
|9| `C7` @0x53 | `00` | `00` | `00` | AOR manual off (only on at 96 Hz), `H:1008`, `P:419` |
|10| `C6` @0x3E3 | `00` | `00` | `00` | gamma select, `P:890` (01 only at 96) |
|11| `60` | `00 00` | `00 04` | `08 00` | `H:1557-1608`; ID>=E2. **[I]** |
|12| `6A` @0x34 | `00` | `00` | `00` | ID>=E4: `00` always (`P:1806`). ID<E4: `00` NS, **`18` HS** |

Rows 4-10 and 12 are table constants [V]. Rows 1 and 11 are computed at run time from the LFD (low-frequency-drive) settings; the bytes above assume the defaults (no fix, scalability 5, min/max 0):
- min divider = fps / min_freq (`HH:1115-1145`: 30 for 60NS, 10 for HS) -> `(div-1)<<2` = `0004` / `002C`;
- max: if max_freq > 60, `60 08 00`; else `(div-1)<<2` (skip mode div 2 -> `00 04`);
- the last three `BD` bytes = `lfd_frame_insertion[max][min]` (`P:646`).
The computed 60NS and HS values reproduce the driver's static defaults `00 04 00 00 01` and `00 2C 14 00 01` (`P:912`), which supports them. [I]

Panel ID gates use the third ID byte (`H:2759-2776`). **The phone's ID is not recorded in the repo**; read it first.

96 Hz: needs `gamma_write` tables interpolated at run time from the panel's flash (`P:1000-1001`). Skip it. 48 Hz: not examined beyond the tables.

### 2.3 Temperature and brightness dependence
Nothing in rows 1-12 depends on brightness or temperature. [V for the index functions] The brightness block does (section 5).

## 3. SoC side

### 3.1 What the vendor changes at run time

| Item | 60 Hz | 120 Hz | Evidence |
|---|---|---|---|
| DSIM `UNDERRUN_CTRL` 0x34 (`cmd_lp_ref`) | `0x21C4` (60NS node), 60hs node `0x4B3` | `0x4B3` | `DTBO:10890,10932,10974`; `WU:769`, `WU:884`; `REG:1444` [V] |
| DSIM `CMD_TE_CTRL1` 0x88 (protect_on<<16, timeout) | at hs 1443: 14880 / 15331 | 7440 / 7665 | `REG:1218-1240`: `hs*99*100/fps/16`, `hs*102*100/fps/16` [V formula, computed values] |
| DSIM `CMD_TE_CTRL0` 0x84 | xres*2/100 = 28 | same | `REG:1233` [V] |
| DECON EWR timer | by fps | by fps | `WU` after the DSIM writes; matters for hibernation exit, which we do not use [I] |
| DISP (DPU clock) floor, from fps alone | 158.6 MHz | 317.1 MHz | `X/dpu30/bts.c:168-193`: `1440*3200*fps*1.147`, divided by ppc 2 (`decon_core.c:5498`; `bts.c:476`). Also at least `hs_clk/16` = 91 MHz (`bts.c:~637`). Window-dependent terms can raise it [V formula, computed values] |
| MIF / INT floor | none / 200000 | 546000 / 400000 | `orchestration/artifacts/92-idle-power.md` lines 59-60 [V as cited] |
| HS clock, PMS, PPS, DSC, window, TE pin | unchanged | unchanged | `dpu_update_display_mode` (`WU:713`) changes only fps, skip counts and `cmd_lp_ref` when the resolution is the same [V] |

Unit of `cmd_lp_ref` was not established. The `DTBO` `display_mode` array carries other values (120: `0x32A`, 60: `0x1CF0`); with `CONFIG_PANEL_DISPLAY_MODE` the panel-mode node value is the one written. [V code path; I that the config is on in stock]

### 3.2 Can 120 Hz use the bootloader's DSI clock and DSC?
**Yes [V by design, I on the phone].**
- One HS clock per panel in DT; the alternatives (1443/1462/1471) are RF-interference hopping, not rate modes.
- DSC is 8 bpp (PPS bytes 4-5 = `30 80`, `BL:307`): 1440x3200x8 = 36.9 Mbit per frame. On 4 lanes a frame takes about 6.3-6.4 ms at 1443-1462 Mbps/lane (6.8 ms at 1362), under the 8.33 ms period. [V arithmetic; I that hs-clk is Mbps per lane]
- **The SoC must also produce a frame within the period.** A DPU clock somewhere between 159 and 317 MHz would be fine at 60 and underrun at 120. The link's spare time does not show which case we are in. Average ARGB fetch also doubles to about 2.2 GB/s. [I]
- We have no DISP clock driver or read-out that I found; stock DISP range is 50-663 MHz (ACPM `dfs_id 0xb040007`, artifact 59). [V as cited]
- Margin is small: about 2 ms of blanking per frame. Anything that slows DMA (MIF lowered by our devfreq work) matters more. Keep MIF >= 546 MHz. [I]

### 3.3 TE
TE stays on the same pin; its rate follows the panel (60 NS -> 60/s, 120 -> 120/s, 120 skip -> 60/s: `X/panel/panel_drv.c:2810-2814` prints te = fps/(hw_skip+1)). [V source] DECON needs no change, it starts a frame per TE. [I]

### 3.4 Resolution modes (1080x2400)
The vendor additionally sends DSC mode, a different PPS, `2A`/`2B`, the `BA` scaler and a level-3 work-around (`P:2453-2476`), and reprograms DECON/DSC for slice width 540 and DSIM resolution. We never program the SoC DSC encoder, so this is a display-pipe re-init, not a panel command. Gain: about 44 % less DPU fetch, at lower sharpness. Not worth it until a full DECON/DSIM driver exists. [V sequence; I judgement]

## 4. Our DCS sender against these sequences

| Need | Status |
|---|---|
| DCS long write 0x39, short 0x05 | same types as vendor (`BL` `send_dcs_buf`) [V] |
| Generic packet types | not needed (vendor's `MIPI_DSI_WR_GEN_CMD` maps to DCS) [V] |
| Sizes | largest switch packet 6 bytes; limit 256; 128-byte PPS already works on wake [V code] |
| Level keys, `B0` gpara | present, identical bytes [V] |
| Reads | up to 16 bytes per transaction, with offset [V] |
| Speed | HS: clears `CMD_LPDT` while sending [V] |
| Raw write from userspace | **none.** `dcs_reg` only selects what to read. A patch is needed (`BL` `dcs_reg_write`) [V] |
| Atomicity | `send_raw` masks and unmasks the DECON trigger per packet; a switch function must set `decon_held_masked` across the whole sequence so no frame lands between `B0` and its write [V code; I that it matters] |
| Timing constant | `FRAME_PERIOD_US 16667` only sizes a timeout; still safe at 120 [V] |
| DSIM registers 0x34/0x84/0x88 | driver maps DSIM already; no writer yet [V] |
| Wake replay | replays the boot snapshot (incl. `60`, `F2`, `B9`, `BD`, `6A`), so **wake returns the panel to the boot rate** (`BL:1174`) [V] |

## 5. Brightness

- Vendor re-sends the whole `set_bl_param_seq` (`P:2332`) on each rate change: gamma_select off, `51` DBV, `C2`@0x11 ELVSS, sync control, `53`, gamma_write `C6`@0x3E4 and `C7`@0, `F7 0F`, AOR value `C7`@0x54, `F4`@0x50 VAINT, `91` IRC, `B1`@0x0D temperature, ACL.
- Which of these depend on the rate: gamma select, AOR manual on/off, HBM transition and sync control differ **only in 96 Hz mode** (`H:737-822`, `H:1008`, `P:890`); gamma_write tables are the 96 Hz ones and are used only with select = 01; brightness/ELVSS tables are indexed by brightness only. [V]
- So **our brightness path stays valid at 120 Hz**: it keeps gamma_sel 00 and replays values that do not depend on the rate. There is no host-side per-rate MTP table for 60NS/120HS; the panel handles that internally. [V that the host sends none; I panel internal]
- If something is wrong it would show as a level or tint step between 60 and 120, or flicker at low brightness. Compare a grey screen at several levels. [A] 96 Hz without its tables would show wrong gamma.

## 6. Staged test plan

Preconditions: hardware watchdog armed, DisplayPort/SSH available as a second screen, brightness mid-range, AC power. Do nothing near reboot-guard time (auto memory `p3s-reboot-guard-timing`).

### Step 0: read only
```
cat /sys/kernel/debug/exynos-dsim-backlight/dcs_state    # panel ID (reg 0x04, 3 bytes), DECON TE counter
cat /sys/kernel/debug/exynos-dsim-backlight/dcs_dump     # ALSO takes the boot snapshot: must run before any switch
for a in 0x19ec0034 0x19ec0084 0x19ec0088 0x19ee0100 0x19ee0104 0x19ee0108; do echo "$a $(busybox devmem $a)"; done
a=$(busybox devmem 0x19f00038); sleep 1; b=$(busybox devmem 0x19f00038); echo $a $b   # low 16 bits: TE/s
grep -i -E 'decon|19f0' /proc/interrupts; sleep 5; grep -i -E 'decon|19f0' /proc/interrupts
```
`0x19ee0100..` is the DSIM PHY PLL (`s.dts:13482` second `reg` entry, which `X/dpu30/dsim_drv.c:2399-2407` maps as `phy_regs`; `REG:409`: P/S in CON0, K in CON1, M in CON2; HS = 26 MHz x (M + K/65536) / P / 2^S, K signed). Reading it and `/dev/mem` being usable are [A]; `dcs_dump` sends key and read packets.

Record the `fps`, `osc_1`, `osc_2`, `te_frm`, `lfd_*`, `osc_sel` slices. Expected for NS 60: `fps=0000`, `osc_1=50`, `osc_2=80`. **Also find the DISP clock** (`grep -i disp /sys/kernel/debug/clk/clk_summary`; if nothing shows it, it needs a small read-only probe of the DISP PLL/mux, as `p3s_clkpeek` does for MIF [A]). **If the slices look like HS values, stop** and revisit: the "60 NS" column is then not the start state.

### Step 0.5: the patch
A debugfs/module knob in `BL`, e.g. `refresh = 60 | 120skip | 120`:
- refuse unless the snapshot is valid and the ID was read;
- hold the mutex and the DECON trigger mask for the whole sequence; wait for one TE first;
- **auto-revert after 10 s** unless confirmed, so a black screen heals by itself;
- journal each packet (existing).

### Step 1: lowest risk, "120 skip" (TE stays 60/s, no DSIM writes)
Stock's `60hs` mode is this path: `panel_refresh_rate 120`, `panel_te_hw_skip_count 1`, `cmd_lp_ref 0x4B3` (`DTBO:10915-10932`). [V] Steps 1 and 2 leave out `set_bl_param_seq` on purpose: its bytes do not change between 60 and 120 (section 5).
```
9F A5 A5 / F0 5A 5A
B0 00 06 BD   BD 00 2C 00 00 02
BD 01
B0 00 17 BD   BD 40
B0 00 03 F2   F2 00
B0 00 44 F2   F2 00
B9 19
B0 00 06 F2   F2 00 10
B0 00 0D F2   F2 00 10
B0 00 53 C7   C7 00
B0 03 E3 C6   C6 00
60 00 04
B0 00 34 6A   6A 00            (6A 18 if ID < E4)
F7 0F
F0 A5 A5 / 9F 5A 5A
```
(skip the three `BD` and the `60` packet if ID < E2.) The vendor also writes `cmd_lp_ref` and the TE window for this mode; this step leaves them at the 60 Hz values on purpose, so tearing on a moving picture would not be a failure of the panel switch (the panel scans at 120 while the SoC is set up for 60). Frames are still produced at 60/s, so DISP is not stressed much. It tests the NS->HS panel switch with the SoC seeing the same 60 TE/s. That TE really stays at 60 is [I] until measured.

Pass: picture intact, TE 60/s, frame interrupts 60/s, `0x0F` self-diag still `C0`, no new DSIM errors in `tx_journal`.

### Step 2: true 120
**Gate: run only if DISP reads at least about 320 MHz** (or has been raised there) and MIF is at least 546 MHz.
Same list with `BD 00 2C 14 00 01`, `B9 09`, `60 08 00`. Then, with DECON idle: `0x19ec0088` = both 16-bit halves recomputed for 120 (halve the values read in step 0), and `0x19ec0034` chosen by which stock table the step 0 value matches:

| step 0 reads (60) | write for 120 | table |
|---|---|---|
| `0x21C4` | `0x4B3` | panel-mode nodes (`DTBO:10890,10974`) |
| `0x1CF0` | `0x32A` | `display_mode` / `cmd_underrun_cnt` (`DTBO:10549,10558`) |
| anything else | **stop** and work out the source first | (the `dsim_freq` entries carry a third set, meaning not established, `DTBO:10438-10494`) |
Pass: TE counter 120/s (both halves of `0x19f00038` count), about 120 frame-start interrupts/s, no DPU underrun messages, no tearing on a moving test pattern.

### Back to 60 without reboot
1. Write back the **snapshot** slices (not constants), `F7 0F`, restore `0x34`/`0x88` to the step 0 values. Constant fallback: the "60 NS" column of 2.2.
2. If the picture is dead: `bl_power` 4 then 0. Blank mode 3 does `28`, `10`, `01` soft reset, PPS, `11`, snapshot replay, `29` (`BL:1294`). [V code; I that it recovers from a bad rate state] Restore `0x34`/`0x88` too, the replay does not touch them.
3. Reboot.

### Step 3: KMS driver (`dp/p3s_dpkms/panel.c`)
- `panel_connector_get_modes` (~line 901): add `1440x3200` at 120 (clock 552960 kHz, same fake totals); keep 60 preferred.
- Apply the rate from the CRTC path through an exported function in the backlight driver. A mode change is a full modeset, and our disable path **puts the panel to sleep** (header comment): special-case a rate-only change (no sleep), or accept a sleep/wake cycle per switch and apply the rate after wake. [I]
- After any wake the panel is back at 60 (snapshot replay): re-apply the current mode, and re-write DSIM registers.
- Vblank timing comes from the frame-start interrupt, so it follows TE; only the mode's clock changes. Re-check `STORM_PER_JIFFY`, the 50 ms watchdog (still fine) and `LATCH_US`.
- Hold MIF >= 546000 and INT >= 400000 while 120 is active.

## 7. Risks

- **Dark or garbled panel**: wrong NS/HS combination, a lost or partly applied sequence, `B0` pointer broken by an interleaved frame, or TE stopping (then flips time out in `p3s_dpkms`). Recovery as above. We have **no panel reset GPIO toggle** in our driver (`BL:1310` comment: no hardware LCD_RESET), so a wedged DDI may stay dark until reboot, or until the bootloader resets it. [I]
- The driver already saw a sticky analog/tint state after sleep cycles without reset (`BL:1310-1318`); treat colour shift after switching as possible. [I]
- Underruns at 120 if DISP, MIF or INT are low: corrupt frames, possibly a stuck DECON needing reboot. [I]
- Wrong `CMD_TE_CTRL1` could stall command transmission. [A]
- **Damage**: low. The switch writes timing, oscillator and LFD registers; no supply-voltage registers, and the brightness values are unchanged. Do not copy bytes from 96 Hz, HMD or factory sequences. No datasheet was available, so this is not proven. [I]

## 8. Not found / not checked

- The phone's panel ID, the bootloader's HS clock and whether it left the panel in NS or HS.
- Unit of `cmd_lp_ref`; whether `CMD_TE_CTRL1` is active with TE on a GPIO.
- DPU clock (DISP) left by the bootloader, and how to set it from mainline if it is too low.
- The vendor's run-time LFD settings (userspace can change them); `TE_HW_SKIP` behaviour was not confirmed beyond the source.
- S-Boot's own panel init; no comparison with other mainline S6E3HAD work.
- The line marked "~" (`bts.c` wclk floor) is approximate. Whether bootloader DISP/ACLK equals the vendor's `disp_qos` domain 1:1 was not checked.
