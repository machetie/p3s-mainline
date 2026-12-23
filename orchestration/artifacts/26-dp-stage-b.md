# DP stage B: link training and BIST picture

## 1. Call sequence, "AUX works" to "BIST picture" (written before coding)

Vendor = `dp/ref/vendor` (cal_2100). Functions: `displayport_reg.c` (reg) and `displayport_drv.c` (drv).

1. `displayport_reg_init`: `phy_init` (stage A `phy`), `function_enable` (PCS, AUX: stage A `aux`;
   SST1 video func: stage B), `sw_function_en(1)` (stage A), `set_lane_map_config` (stage B).
2. `displayport_full_link_training`: DPCD caps, 0x00E interval; `phy_reset(1)` (TXCLK_SEL_MODE=1,
   OSC, CMN00BD INIT then CMN reset asserted); `phy_init_setting`; `phy_set_link_bw` (CMN00B9[5:4]);
   `phy_mode_setting` (lane mux/enable 0xF for pin C, TRSV0413/0813 = 0xA1); lane count; ENHANCED_MODE;
   60 us; `phy_reset(0)`; DPCD 0x100/0x101; `wait_phy_pll_lock` then TXCLK_SEL=1.
3. Clock recovery: PCS TPS1 (scrambler bypass), DPCD 0x102=0x21; loop: `set_phy_tune` per lane,
   DPCD 0x103-0x106, wait, 0x202/0x203, adjust from 0x206/0x207.
4. Equalisation: TPS2, DPCD 0x102=0x22; same loop with 0x202-0x204 (CR, EQ, lock, align). Success:
   PCS normal, DPCD 0x102=0.
5. `displayport_reg_set_bist_video_configuration` -> `set_video_configuration` (VESA range, 8 bpc, RGB,
   timing, sync polarity, `set_video_clock` M/N, `set_active_symbol` TU, master timing gen,
   VIDEO_MODE=0), BIST_TYPE, CTS_BIST_EN=0, `set_video_bist_mode` (STRM_VALID_FORCE|CTRL, BIST_EN).
6. `displayport_reg_start`: MST_STREAM_1_ENABLE, VIDEO_EN.

Lane mapping (pin C), by `sw_sel` (vendor `dp_sw_sel = !usb_dir`, drv line 3324):

| sw_sel | PCS 0x3004 (`set_lane_map_config`) | PHY lane 0,1,2,3 takes DP lane (`set_phy_voltage_and_pre_emphasis`) |
|---|---|---|
| 0 | 0,1,3,2 (0x2310) | 0,1,3,2 |
| 1 | 3,2,0,1 (0x1023) | 2,3,1,0 |

t2s versus vendor, and what is followed:
- `sw_sel = !usb_dir`: same in both. Followed, read live. Stage A dmesg shows usb_dir=1 at orient 2, so
  sw_sel=0, which disagrees with the vendor bigdata label (sw_sel=1 = CC2). Override: module param `sw_sel`.
- t2s is pin D, 2 lanes; vendor pin C, 4 lanes followed.
- t2s runs `pma_default_sfr_update` (USB combo PHY code) before training; vendor DP code does not. Vendor followed.
- t2s uses stream clock 148142 kHz (matched to its DECON2); vendor nominal pixel clock followed.
- t2s sets ROPLL_EN (CMN0051) and overrides CR/EQ limits; not followed.
- t2s does LH_PWR_ON from the DECON path; off by default here (module param `lh`).

## 2. Result

- Built on <build-host> against `build/v103-extdisp-wd-hs` (the plan's `O=` path was masked; all p3s build dirs
  report `7.3.0-p3s-rescue+`), `W=1`: exit 0, 0 warnings. vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`.
- `dp/p3s_dp/wd/p3s_dp.ko` sha256 `e7e0bc7e89423f619083e7b6e0b48f35f04734d595d8a9d79f4cf83ce7f7be0e`
- Nothing has run on the phone. No functional test exists beyond the build and `sh -n` on the scripts.
- `dp/p3s_dp/p3s_dp.ko` (top level) is a stale stage A file; use the one in `wd/`.
- Run: copy `wd/p3s_dp.ko`, `stage.sh`, `run-b.sh` to `/root/dp/`, then `/root/dp/run-b.sh` (or `run-b.sh 720`).
- `run-b.sh` assumes the typec state file has the text `orient 1` or `orient 2` (also accepts `=` or `:`); it stops and prints the file if not.

## 3. Commands and what they write

| Command | Writes |
|---|---|
| `dpcdrd <addr> <len>` | nothing (AUX read; hex arguments, len <= 10 hex) |
| `train` | sink DPCD 0x600=1, 0x100-101, 0x107-108, 0x102, 0x103-106. Link: CLK_CONTROL[5:4], 0x1c bit0, LANE_COUNT, PCS 0x3000/0x3004/0x3008, SST1_MAIN_CONTROL[5]. PMA: CMN00BD, init set (stage A `phy` values), CMN00B9[5:4] rate and [3:0], CMN00B8 mux and SSC_EN, TRSV0413/0813, lane tune 0x810/0x1010/0x1810/0x2010 (+0..0x10) |
| `bist` | SST1: timing 0x5414-0x5430, VIDEO_CONTROL, M/N 0x5044-0x5050, TU 0x5080-0x509c/0x5104, 0x5408, MAIN_CONTROL, BIST_CONTROL, MST_STREAM_1_ENABLE 0x2010, VIDEO_ENABLE (0x1c bit4 only with `lh=1`) |
| `bistoff` | VIDEO_ENABLE, STRM_VALID, BIST_EN, stream enable off |
| `restore` / rmmod | video off, PCS normal, DPCD 0x102=0 and 0x600=2, oscillator clock, GPIOs to input, undo all registers |

Not touched: CLKRST LINK_PCLK_SEL, LINKCTRL FORCE_PIPE_EN, anything in the combo block beyond SECPMACTL.

## 4. Source of each value

Verbatim from vendor cal_2100: swing/pre-emphasis table (all 80 values checked by script against `phy_tune_parameters`), PHY init
and mode values, rate codes in CMN00B9, lane map and tune-lane mapping, order of phy reset / clock select,
CR and EQ DPCD bytes (0x21, 0x22), max-reached bits, M/N formula (`stream>>2` and `ls` in kHz), TU formula,
video and BIST register sequence, register offsets and bits.

From the kernel header `v4l2-dv-timings.h`: the three mode timings.

Not verifiable from `ref/` (the vendor `displayport.h` is missing), taken from t2s or the DP spec:
TPS1=1 / TPS2=2 in PCS_CONTROL, sync polarity encoding (1 = negative), BIST type 0 = colour bar
(t2s saw bars; types 1 and 2 assumed to be the other bar patterns), max swing/pre level 3.

My own choices (guesses or deliberate deviations):
- Retry limits follow the DP spec (5 at one swing, 10 CR total, 6 EQ), not the vendor's counters.
- AUX read interval when DPCD 0x00E is 0: 100 us CR, 400 us EQ (vendor 100 us for both).
- DPCD 0x600=1 before training, and 0x107/0x108 writes: not in vendor training.
- TPS2 only (sink reports no TPS3/TPS4).
- No AVI/SPD infoframes, no interrupts (vendor does both).
- `sw_sel = !usb_dir`, see section 1.

## 5. Expected dmesg on success

```
p3s_dp: cmd train: start
p3s_dp: DPCD W 600: 01 (ret 0)
p3s_dp: train: sink caps 11 0a 84 01 interval 0, usb_dir 1 -> sw_sel 0
p3s_dp: train: rate 0x0a lanes 4 sw_sel 0 enhanced 1 ssc 0
p3s_dp: DPCD W 100: 0a 84 (ret 0)
p3s_dp: train: PLL_LOCK=000000?? (bit 4 set) ...
p3s_dp: train: CR #N ... lane0..3 CR=1
p3s_dp: train: EQ #N ... lane0..3 CR=1 EQ=1 LOCK=1, interlane_align=1
p3s_dp: train: RESULT OK rate 0x0a lanes 4 sw_sel 0 status 77 77 ??
p3s_dp: cmd train: 0
p3s_dp: bist: TU int .. ; bist: 1920x1080 148500 kHz type 0 running
p3s_dp: bist: sink DPCD 200-205 = .. (stream in sync: 1)
```
(Illustrative, not captured.)

## 6. Likely failure points

1. **BIST runs but no picture** (`stream in sync: 0`, or MVID_MON 0). Unproven that BIST runs without DECON2:
   t2s's BIST successes had DECON2 set up. Try `echo Y > /sys/module/p3s_dp/parameters/lh`, `bistoff`,
   `bist`. Read `dpcdrd 200 6`, MVID_MON and DEBUG_FSM in the log. If the stream clock is missing, the next
   slice needs the DECON2 pixel clock. Also try `bist 720` (rules out bandwidth/TU).
   Do not use `bist 480` first: polarity encoding is the least certain there.
2. **Clock recovery fails on all lanes, or status stays 00.** Likely the PMA lacks the defaults the USB PHY
   driver would normally load: t2s trained only after `t2s_dp_pma_default_sfr_update` (t2s_dp_probe.c line 748;
   also see `t2s_dp_combo_enable`, line 1153). Vendor DP code does not do it, and with the `-hs` DTB nobody has
   here. Port that next. Also check the PLL_LOCK line, then `rate=0x06`, `ssc=1`.
3. **Some lanes fail, or training passes and the picture is missing/garbled: lane mapping.** `rmmod`, reload
   with `sw_sel=1` (or `echo 1 > /sys/module/p3s_dp/parameters/sw_sel`, then `bistoff`, `train`, `bist`).
   A wrong map can still train. `lanes=2` / `lanes=1` isolates a bad lane (2 lanes at HBR still carry 1080p60).
4. Swing levels: compare "sink wants" with what is applied; if the sink keeps asking for more, check the tune
   writes with `wlog`.
5. M/N or TU: picture flickers or monitor says out of range. Try `bist 720`; t2s used a stream clock 0.24% low
   only to match DECON2.

After any replug: `restore`, `rmmod p3s_dp`, start over.
