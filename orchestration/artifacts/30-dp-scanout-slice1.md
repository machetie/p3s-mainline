# 30. DP scanout slice 1: `recon2`, `decon bg`, `decon fb`, `decon off`

Implements slice 1 of artifact 27. **Built, not run on hardware.** Code: `dp/p3s_dp/p3s_dp.c`.

Module: `dp/p3s_dp/wd/p3s_dp.ko`, sha256 `f353153429a9fc11291eccf165c410bc338818c6e3c48037262b2ab3a9181a14`,
vermagic `7.3.0-p3s-rescue+`. Built on <build-host> with `W=1`: exit 0, 0 warnings.

## Commands

All arguments are **hex**. 148500 kHz = `24414`, 148142 = `242ae`.

| Command | Needs | Effect |
|---|---|---|
| `recon2` | nothing | read only |
| `decon bg [rrggbb] [khz]` | `train`, no BIST | default `ff8000` (orange), `24414` |
| `decon fb [win] [ch] [fmt] [khz]` | `train`, no BIST | default `0 2 4 24414`; limits win 0-f, ch 0-7, fmt 0-7 |
| `decon stat` | decon up | reads counters and error registers, DPCD 200-205 |
| `decon off` | | stop DECON2, stop stream, undo only the decon writes |
| `restore` / rmmod | | DECON2 stop first, then as before |

`bg` and `fb` are each a full start from stopped. Use `decon off` between them (`-EBUSY` otherwise).
While DECON is up, `train`, `phy`, `aux`, `apb` and `bist` return `-EBUSY`.
kHz range is 100000-170000 and must fit the trained link.

## Reads and writes

### `recon2` (no writes)
- DECON0 owner maps `19f00100`, `19f00108`, `19f0010c`, and also `19f00104`, `19f0011c`, `19f00120`.
- DECON0 wincons `19f30000 + 0x1000*n`, n = 0-15; for enabled ones `19f1000c/10 + 0x1000*n`.
- Panel DPP channel (from the enabled wincon) and channel 2, at `19cb0000 + 0x1000*ch`:
  `+0, 8, 10, 14, 18, 40, 408, 410, 440`. A channel above 7 is not read.
- `19f02020` (DECON2 GLOBAL_CON), `19f2c000` (DPIF_SEL2).

### Gate in `decon bg` / `decon fb` (before any write)
Reads `19f00100/108/10c`. For `fb` it refuses with `-EBUSY` if the window or channel nibble is 0 (DECON0),
or if any of the 16 DECON0 wincons is enabled and is that window or maps that channel.
`bg` requests no window or channel, so it only reads and logs. An all-ones channel map gives `-EIO`.
`echo 1 > /sys/module/p3s_dp/parameters/force` overrides both checks. With `force=1` and the panel's channel,
`fb` would reset the panel's DMA channel, so do not do that.

### `decon bg` and `decon fb`, in order
Before the first write `decon` reads `19f02020`. Every DPU page is read (announced) before its first write.
`P` = `19f02000`, `ch`/`win` as given.

1. `19f2c000` bits 2:0 = 2.
2. SST1 (`10ab0000 +`): `5400` bits 9:8 = 0, `5450` bit 3 = 0; `5400` bits 7:0 format/polarity;
   `5414 5418 541c 5420 5424 5428 542c 5430` timing; `5044 5048 504c 5050` M/N; `5000` bit 11 = 1, bit 6 = 0;
   `5104 508c 509c 5080 5084 5088 5090 5094 5098` TU; `5408`, `2010`, `5404` bit 0; `001c` bit 4, poll bit 5.
3. P`+20` bits 1:0 = 0, P`+50` bit 31, poll `+20` bit 4 = 0; poll `+50`; `+20` bit 28 (SRESET), poll clear.
4. Table, P`+`: `030 03c 200 210 220 290 29c 300 340 400 404 410 414 418 41c 420 424 428 42c 430 434 438
   43c 440 444 448 44c 450 470 4b0 4b4 4d0 4d4 4f0 4f4 4f8 4fc 500 504 510 520 524 640 650`
   (values in `decon2_init`). Then `+20` bits 0,1,8,20 = 0; `+30` bit 0 = 0; `+224`, `+228` background;
   `+70`, `+74` pending clear.
5. DECON2 wincons `19f50000 + 0x1000*n`, n = 0-15: read, clear bit 0 where set.
6. `fb` only:
   - reads `19f10004 + 0x1000*win`, DMA `+0`, DPP `+4`;
   - resets: DMA (`19cb0000 + 0x1000*ch`) `+0` bit 8, DPP (`19cd0000 + 0x1000*ch`) `+4` bit 0;
   - DMA `+`: `000 008 010 014 018 040 044 070 100 110 130 134 184 200 204`, copies `400 408 410 414 418
     440 444 470 500 510 530 534 584 600`, then `004 = 07fb0001`;
   - DPP `+`: `010 020 034 038 03c 138 13c` (t2s also writes the read-only `024/030`; skipped);
   - window `19f10000 + 0x1000*win` `+000 004 008 00c 010`; wincon `19f50000 + 0x1000*win = ch<<4|1`;
   - P`+50` bit `win`.
7. P`+20` EN|EN_F, P`+50` bit 31, poll `+20` bit 4 = 1 (100 ms), then the report below.

`decon stat` (also printed at the end of a start), reads only: P`+020 050 004 2b0 070 200`; SST1
`5020 5024 5028 5054`; with `fb`, wincon `19f50000 + 0x1000*win`, DMA `+008 010 040 004 740`, DPP `+03c`;
DPCD 200-205. P`+070` bit 4 is the resource-conflict flag. A readback that differs from what was written
means the write was dropped.

Every persistent write is logged and has an undo entry (table enlarged from 160 to 384).

### Safety: resets, enables and shadow requests target DECON2 only (line numbers in `p3s_dp.c`)

| What | Line | Address |
|---|---|---|
| disable EN/EN_F | 1785 | `19f02020` |
| shadow request at stop | 1786 | `19f02050` |
| DECON soft reset | 1909 | `19f02020` (`con`) |
| window shadow request | 2017 | `19f02050` |
| enable | 2112 | `19f02020` |
| global shadow request | 2115 | `19f02050` |
| IDMA / DPP soft reset (not DECON) | 2000, 2006 | the gated DPP channel only |

`dpu_wptr()` (line 1546) refuses any write to DECON0's page `19f00000`, DECON0 wincons `19f30000`,
`19f02100-120`, `19f02570` and anything outside the mapped windows. No SysMMU, DPUF1, DPU QCH or CMU
address is mapped by the new code.

## Verbatim versus inferred

**Verbatim from t2s** (`t2s_dp_probe.c`): DECON2 table values; DPP2 DMA and DPP values; window `+0/4/8`
(`1`, `00ff0d02`, `060b060b`); wincon `ch<<4|1`; DPIF_SEL = 2; `DATA_PATH_CON` = 8; pending-clear masks;
order route, SST1 config, LH_PWR_ON, DECON2 setup.
(t2s writes `DATA_PATH_CON` once before the SST1 config as well; here it is only written after the DECON2 reset.)
**Vendor** (`regs-decon.h`, `regs-dpp.h`, `dpu.dtsi`): register offsets and bit positions, format codes,
background colour layout, channel addresses.

**Mine / inferred:**
- Owner nibble 0 = DECON0, 2 = DECON2, 7 = free.
- DECON2 runs with zero windows (`bg`).
- Crop geometry: SRC `0c8005a0`, IMG `043805a0`, window `000000f0`-`0437068f`, base `fa000000`,
  stride = SRC width.
- Format field replaced by the argument; kHz default 148500 (t2s uses 148142).
- Left out of t2s's DECON2 table: `000` (version), `020` (handled by bits), `060/064/068` (interrupt
  enables; we have no handler), `100-120`, `2b0` (level, read back instead), `570`.
- Left out of t2s's window table: `040/044`, the `+0x800` copies, `d10-d1c`; no wincon `+0x800/+0x1800`.
- Only the used window's shadow bit is requested (t2s requests all `0xffff`).
- LH_PWR_ON is cleared when the stream stops.
- A stop timeout has no fallback: it is reported and nothing else is touched.

## Phone procedure (lead, one command at a time)

Load the watchdog and confirm pstore first. The module now loaded on the phone is the old one and has no
`recon2`.

0. `/root/dp/stage.sh restore`, `rmmod p3s_dp`. Copy `wd/p3s_dp.ko` and `stage.sh` to `/root/dp/`; check the sha256.
1. `/root/dp/run-b.sh` (insmod, stage A, train, BIST). Expect `train: RESULT OK rate 0x0a lanes 4` and the bars.
2. `/root/dp/stage.sh bistoff`. Expect `video stopped`; monitor goes blank.
3. `/root/dp/stage.sh recon2`. Expect per-channel and per-window owner lines, then
   `recon2: DECON0 window N ON, channel C, 0,0 to 1439,3199`,
   `recon2: chC base fa000000 src 1440x3200 ... format F (...)`,
   `recon2: panel window N channel C base fa000000 (want fa000000) src 0c8005a0 (want 0c8005a0): match`,
   `recon2: suggested: decon fb W C X 24414`.

**Gate. Continue only if all hold:** `match`; the panel's window and channel show owner 0 (this confirms
the encoding); the suggested window and channel show owner 7 or 2. Use the suggested arguments below.
- `GATE FAIL` or `MISMATCH`: stop, send the log.
- Owner values do not fit (panel not 0, or everything 0): stop; the encoding is wrong. Do not reach for `force`.
- `no default choice`: pick a window and channel (0-7) that are free and not the panel's.

4. `/root/dp/stage.sh decon bg`. Expect `LH_PWR_ON status=1`, `VIDEO_CONTROL=` with bits 9:8 = 0,
   `BIST_CONTROL=` with bit 3 = 0, `DECON2 stopped`, `DECON2 RUN=1`,
   `stream in sync: 1`, `decon: running, 148500 kHz, background only`. Monitor: solid orange. Phone panel unchanged.
5. `/root/dp/stage.sh decon stat` twice, 10 s apart. Frame count `19f02004` should rise by about 600.
6. `/root/dp/stage.sh decon off`. Expect `DECON2 stopped`, `stream stopped`, `N register writes undone`.
7. `/root/dp/stage.sh decon fb <W> <C> <X> 24414`. Expect `decon: running, 148500 kHz, splash crop`.
   Monitor: top 1080 lines of the console, 1440 wide, black bars of 240 each side.
8. On the phone: `echo hi > /dev/tty0` (appears live);
   `printf '\033[31mRED\033[0m\n' > /dev/tty0` (must be red). If text is below line 1080, `clear > /dev/tty0` first.
9. `decon stat` twice, 10 s apart; then `decon off`, or `restore` to finish.

Note `stage.sh` reports the exit status; after any failure read `status` before the next command.

## Likely failures

| Symptom | Try |
|---|---|
| `recon2` hangs or resets the phone | The last `R <addr> (...) ...` line without a value names the address. Send it |
| `GATE ... refused` | Choose another window/channel from `recon2`. Nothing was written |
| `LH_PWR_ON status=0` | Continues anyway. If there is also no picture, `decon off` and send the log |
| `SRESET did not clear` or reset timeout | `decon off`, then stop |
| `did not reach RUN` | `decon off`. For `bg`, DECON2 may need a window: go on to `decon fb` (step 7) |
| RUN=1, frame count stuck | `decon stat`: check `19f02050` pending and `sst1 int` values; `decon off` and retry once |
| Frames advance, `stream in sync: 0`, black | Check `DPIF_SEL2` = 2 in the `W 19f2c000` line; try `242ae`: `decon bg ff8000 242ae` |
| Picture with a thin line or flicker | Clock mismatch: `decon off`, rerun with `242ae` |
| `bg` works, `fb` black or `dma irq` / `cfg err` set | DMA problem: send `decon stat`; try format `7` |
| Red text shows blue | Format: `decon off`, then X variant with R/B swapped (`4` and `5`) |
| Picture sheared | Panel stride is not 1440*4; send `recon2` log |
| `TIMEOUT: DECON2 still running` | Nothing else was touched. `decon stat`, save the log, reboot rather than rmmod (rmmod leaves DECON2 running) |
| Black bars or background right, but no console in the middle (RUN=1, no `dma irq`/`cfg err`) | Send `decon stat`. Needs a rebuild; candidates: request all window shadow bits (`ffff`), t2s's window `+040/044/d10-d1c`, its wincon `+0x800` copy |
| Phone panel disturbed | `decon off` at once; if it stays wrong, reboot |

## Risks and assumptions
- The vermagic reads `7.3.0-p3s-rescue+` although the build used `build/v103-extdisp-wd-hs`; confirm `insmod`
  accepts it (`uname -r` on the phone).
- `decon bg` leaves SST1, DECON2 and DPIF_SEL changed until `decon off` or `restore`.

## Not verified
Nothing has run on the phone. `bg` with no window, the owner encoding, and every DECON2/DPP2 value on
p3s are untested. `run-b.sh` is unchanged and no `run-c.sh` was added, so the scanout steps stay manual.
