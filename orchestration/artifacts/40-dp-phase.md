# 40. Shifted picture after a scanout restart: start-order A/B (`vid_late`)

**Built, not run on hardware. The cause is a hypothesis, and the references do not support it** (below).

## Vendor start order (`dp/ref/`)

| Finding | Source |
|---|---|
| `displayport_reg_start()`: stream enable, unmask underflow interrupt, `VIDEO_EN`. No LH power, no FIFO reset | `vendor/displayport_reg.c:1681-1686` |
| Video config, then `displayport_reg_start()`, inside `displayport_enable()` (DP subdev `s_stream`) | `vendor/displayport_drv.c:2774-2786`, `:3078-3084` |
| After state ON, the driver then waits for `decon_run`: video seems to be on before DECON runs (inference) | `vendor/displayport_drv.c:1511-1522` |
| Underflow is read-and-cleared in the IRQ handler and logged only when `decon_run == 1`; no recovery | `vendor/displayport_drv.c:2249-2253` |
| LH power is in `decon_reg_start()`, before DECON enable (**second-hand**) | `t2s/t2s_dp_probe.c:2745-2754`, `:2441-2449` |
| t2s port: stream and video enable, then LH, then DECON enable | `t2s/t2s_dp_probe.c:2055-2056`, `:2441-2449` |

The vendor DECON source (`decon_reg.c`, `decon_core.c`) is **not** in `dp/ref/`, so the order between DP enable and
DECON start is not confirmed. I found no SST FIFO reset. Nothing found supports "enables after RUN".

## Change (`dp/p3s_dp/p3s_dp.c`)

`vid_late` (0644, read once per start). DECON2 setup and `skip` behaviour as before.

| `vid_late` | Order |
|---|---|
| 0 | config, MST, VIDEO, LH, DECON2 init, DECON2 enable, RUN (the old order) |
| 1 (default in `extmods-phase`, not in phase2) | config, DECON2 init, LH, DECON2 enable, RUN, MST, VIDEO |
| 2 | config, DECON2 init, DECON2 enable, RUN, MST, VIDEO, LH |

Deviation from the task: 1 keeps LH before DECON2 enable (the one vendor-derived note; without LH, DECON2 might not
reach RUN). 2 is the literal "all three after RUN". No RUN: the late enables are skipped, the start fails.

All modes, after RUN and the enables: clear SST1 int0 bit 8 only, wait 50 ms, log
`decon: FIFO underflow persists` if set again (no retry). DPCD 0x205 is read after that.

### Underflow lines in `dmesg` (the old line changed meaning)

| Line | Covers |
|---|---|
| `decon: sst1 int0 during start ... (underflow 0/1)` | everything latched up to RUN and the late enables; then bit 8 is cleared |
| `decon: FIFO underflow persists` | the 50 ms after that clear |
| `decon: sst1 int0: MAPI FIFO UNDERFLOW` (from the report) | the 100 ms after the clear, no longer the start |

Do not read a vanished third line as a fix.

## Build

`out/extmods-phase/` (`SHA256SUMS`, build logs), from `~/s21Ultra/dp-phase/` on the build host: `W=1`, 0 warnings,
`src/wt-replug` + `build/v103-merged3-hs`, vermagic `7.3.0-p3s-rescue+`. **Includes the detection changes of
artifact 38.** `p3s_dpkms.ko` is byte-identical to `extmods-detect/`. `extmods-merged3/` has neither change.
Older builds have the same vermagic: check sha256.

| File | sha256 |
|---|---|
| `p3s_dp.ko` | `e0c8ccc78a46a8c718b0e361e4ceb919ce20b5ea17712e4b89032545a28aea9a` |
| `p3s_dpkms.ko` | `1c026e909ffb75a70cfa147b71a14349496c533cd0bee07dc2d1896c05d66fc5` |

## A/B test (lead)

Preconditions as artifact 38, but with **merged3** booted. Load as there (`vid_late` defaults to 1).

```sh
echo 0 > /sys/module/p3s_dp/parameters/vid_late   # or 1, 2; applies at the next start
```

1. Baseline with `vid_late=0`: 20 replugs, each followed by a mode set with a picture that has clear left/right edges.
   If nothing shifts, a comparison says nothing: raise N or find a trigger first.
2. 20 replugs with `vid_late=1`, then alternate blocks of 10 (0, 1, 0, 1) so drift does not look like an effect.
3. In each block also 10 scanout restarts **without** replug (quit and restart the mode set).
4. Per start record: `vid_late`, replug or restart, orientation, shifted (and how far), `dmesg`: `LH_PWR_ON status`,
   `DECON2 RUN`, `sst1 int0 during start`, `MAPI FIFO UNDERFLOW`, `FIFO underflow persists`, `stream in sync`.
   The sync bit is not comparable across modes: in 1 and 2 DPCD 0x205 is read about 100 ms after video enable, in
   0 much later. Before counting a 0, wait 1 s and re-read with `/root/dp/stage.sh decon stat`.
5. If 1 still shifts, try `vid_late=2`.

Stop and report on: no RUN, `DECON2 still running`, a hang, or no picture. `echo 0` to `vid_late` returns to the old
order (after a failed stop, reboot).

## Artifact 38's detection tests on merged3

Use `extmods-phase2/` and load it with `start_retries=0` for those tests
(`insmod p3s_dp.ko sbu_sel=0 pn_inv=1 start_retries=0`), so a missing picture is not confounded. In step 7 there, merged3
also tries alt mode as power source, so `altmode` values other than 0 are normal.

## Not proven

- The default changes the start order and has never run. Stream enable while DECON2 already runs could itself
  give underflow, overflow or a random phase.
- That the shift comes from the start order at all: artifact 35 saw a horizontal wrap from `decon flip`, with no
  stream restart.
- That underflow at every start matters: the vendor ignores it until DECON runs.

## Slice 2: ten off/on cycles (`extmods-phase2`, supersedes the build and A/B default above)

Log: `dp/results/phase-10restarts.dmesg` (`vid_late=1`). Line numbers below are its file lines. "Start n" is the
n-th `api scanout start`.

### What the log shows

| Start | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | after reload* |
|---|---|---|---|---|---|---|---|---|---|---|---|
| persists | yes | no | yes | no | yes | yes | no | yes | no | yes | n/a |
| line | 357 | - | 1183 | - | 2025 | 3199 | - | 5527 | - | 7910 | (ends 9339) |
| `link lost` before it | | | | | | 2230 | 3395 | 4558 | 5723 | 6894 | |

\* The reloaded module was **an older build without `vid_late`**: no `during start` line, enables before DECON2
  init, and no `persists` check. It does report `MAPI FIFO UNDERFLOW` with a picture. It says nothing about parity.

- **Good and shifted starts: no register write differs** between start 1 (shifted) and start 2 (good); only the
  SST1 int0 readback (`180` vs `080`). Some DECON2 init registers (`19f02414`-`19f024f4`) read odd old values after
  SRESET in starts 3 and 6, but not in start 1, which was also shifted: not the cause.
- **Stops:** stops 2, 3 write the same values; stop 6 and 7 differ only in such DECON2 old values. No stop writes
  PHY, PLL, clock or lane registers or DPCD 0x600. DPIF_SEL2 goes 4 -> 2 at start and back to 4 each time.
- **The flip survives a full link SW reset and PHY re-init** (alternation in starts 6-10, each with one). So it is probably outside the DP link block (DECON2, DPU, LH bridge or sink); **no SST1 reset or FIFO
  clear is supported**, none added. The parity breaks once, at start 5/6.
- **Link lost starts at start 6**, after the monitor's USB hub and touch re-enumerated in the middle of start 5's
  scanout (lines 2083-2088), with no `p3s_dp` write nearby. The monitor apparently reset itself; "stops degrade the
  link" is not supported. From then on the link check fails after every stop.
- **No signal vs. working:** start 7 (retrain path) and the start after reload do the same register writes from
  `api recon` on, apart from extra AUX traffic and the enable order (and the int0 bit). But the reload also brought
  an older module, and all five no-signal starts were `vid_late=1` after a fresh training. Candidates: timing (PHY
  isolated about 30 ms, sink D3 to D0 about 130 ms, lines 2251-2682), module state not visible in writes, or the
  monitor's own state. **Unexplained; not fixed.**
- **DPCD 0x205 is no proof of a picture:** it reads 0 on kept-link starts (1-5, with a picture) and 1 on every start
  after a fresh training, both no-signal ones and the working one after reload.

### Vendor stop path

`displayport_disable()` (`vendor/displayport_drv.c:2808`): `displayport_reg_stop()` = mask underflow interrupt and
`VIDEO_EN` off (`displayport_reg.c:1696-1699`), BIST mode 0. No SW reset, no function-enable toggle, no FIFO clear,
no wait for video-off. SW reset and init happen on plug (`displayport_drv.c:1618`), deinit on unplug (`:1705`,
`displayport_reg.c:1493`). `CLEAR_MAPI_FIFO`/`CLEAR_PIXEL_MAPPING_FIFO` (`regs-displayport.h:603-607`) are never used.
We differ by also clearing `MST_STREAM_1_ENABLE` and LH power on stop; left as is (DECON source not available).

### Change (`p3s_dp.c`)

- `start_retries` (0644, default 2, clamped 0-2): if the underflow persists, `decon_shutdown()`, undo the decon
  writes (the `decon off` path without freeing the `decon ram` buffer) and start again: `decon: start retry N`.
  Still persisting: `-EIO`; `p3s_dp_scanout_start()` then stops everything. 0: log only, as before.
- `vid_late` default 0 (the pre-change order).
- The link check now logs why: `api: link check: AUX error N` or `DPCD 202-204 = ..`.

### Build

`out/extmods-phase2/` (`SHA256SUMS`, logs), from `~/s21Ultra/dp-phase2/`: `W=1`, 0 warnings, `wt-replug` +
merged3, vermagic `7.3.0-p3s-rescue+`. **Still includes artifact 38's detection changes.** Check sha256.

| File | sha256 |
|---|---|
| `p3s_dp.ko` | `c24fb74779575fd0a6951fed14d51a387d1b648ba86b650d17e9983f8dea4c67` |
| `p3s_dpkms.ko` | `1c026e909ffb75a70cfa147b71a14349496c533cd0bee07dc2d1896c05d66fc5` |

### Phone test (lead; merged3 booted)

`insmod p3s_dp.ko sbu_sel=0 pn_inv=1` (so `vid_late=0`, `start_retries=2`), then `insmod p3s_dpkms.ko
backend=decon2`. Replug the monitor. Run ten niri output off/on cycles 12 s apart; then
`echo 1 > /sys/module/p3s_dp/parameters/vid_late` and ten more (where `persists` is known to match the picture).

Per start record: picture and shift (owner), `during start`, `FIFO underflow persists`, `sst1 int0: MAPI FIFO
UNDERFLOW`, `start retry N`, `link check`.

Expected: `decon: sst1 int0 during start ... (underflow 1)`, then `decon: running` and `api scanout start: 0`. A bad
start: `FIFO underflow persists`, `decon: running` (printed before the retry), `decon: start retry 1`,
`DECON2 stopped`, `stream stopped`, a second start, `api scanout start: 0`. No shifted picture. Report any
`retry 2`, `persists after 2 retries` (`scanout start: -5`, screen dark), a shifted picture without `persists`, and
all `api: link check` lines.

No signal: before reloading anything, `echo 0 > .../vid_late`, do one off/on cycle, record whether the picture is back.

### Not proven

- The flip was observed with 3 s between stop and start; an immediate retry may not flip it.
- If every attempt persists (as `vid_late=2` always did), there is now no picture instead of a shifted one.
  `start_retries=0` restores that.
- "persists" matching "shifted" rests on five owner observations, all with `vid_late=1`. At the new default 0 it is
  unvalidated: an underflow that latches after the 50 ms check would be missed (the guard does not retry). The
  check is not widened, because a harmless late underflow would turn every start into `-EIO`.
- The retry does nothing for the no-signal state. Next things to try there: a delay between sink D3 and the new
  bring-up in the link-lost path, and checking whether the monitor switched input.
- Nothing has run on the phone.
