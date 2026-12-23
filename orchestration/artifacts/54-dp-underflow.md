# 54. DP start-up FIFO underflow: two sequencing variants (`vid_late=3`, `stop_mode=1`)

**Built, not run on hardware. Root cause not pinned down.** Defaults are unchanged.

Paths: `dp.c` = `dp/p3s_dp/p3s_dp.c` (line numbers for source sha256 `d799b929785ebe5e8b27d46552b2e1276c7c95a2904fc2617993d2bfe4e7c95e`; a merge shifts them). `X` = vendor Exynos 2100 DECON source, in the session
scratchpad `/tmp/claude-1000/s/567814086368/scratchpad/gs101cmp/x2100/` (not durable; hashes at the end). `vreg` =
`dp/ref/vendor/displayport_reg.c`. `990` = m1dnight patch `0926-drm-tiny-add-an-Exynos-990-DisplayPort-driver-for-th.patch`
(line numbers of the patch file). `9820` = pulpoff `exynos9820-decon-kms.c` / `exynos9820-dp.c`.

This replaces artifact 40's "the vendor DECON source is not available": it is, and it was used here.

## Compared and equal (not the cause, by source)

| Item | Ours | Reference |
|---|---|---|
| TU integer/fraction/threshold | `dp.c:1384` | `vreg:777-860` |
| Stream clock M/N master = kHz >> 2 | `dp.c:1371` | `vreg:755-769` |
| Data path 0x200=8, DPIF_SEL2=2 | `dp.c:2007`, `:2332` | `X/decon_reg.c:555-560` |
| SRAM 0-2 (0x210=0x111), OF_SIZE_0, OF threshold 1H (0x29c=5), EWR (0x300=1) | `dp.c:2007` table | `X/decon_reg.c:221-250`, `:1727-1732` |

Good and bad starts in `phase-10restarts.dmesg` read the same frame count (7), outfifo level (`c04`) and MVID_MON (0).
The log has no `fps` line, so the DECON2 pixel rate is unmeasured. `during start ... (underflow 1)` is set on all ten
starts, good ones included: **only `FIFO underflow persists` / `start retry` tell a bad start.**

## Differences found, ranked by likelihood of causing it

**H1. Stop sequence (`stop_mode`).** Every restart and every retry goes through it.

| | Vendor | Ours (default) |
|---|---|---|
| DECON off | clear `EN_F` only, shadow request, wait RUN off; instant off only on timeout (`X/decon_reg.c:95-98`, `1400-1432`, `1848-1854`) | clears `EN\|EN_F` at once, mid-frame (`dp.c:1856`) |
| Order after | LH off (`X/decon_reg.c:1421-1427`), DECON reset (`:1861-1863`; the DP stop passes `rst=true`, `X/decon_core.c:912`), `VIDEO_EN` off (`vreg:1696-1699`) | video off, `MST_STREAM_1` off, LH off; no reset (`dp.c:1868`, the non-`stop_mode` branch near `:1894`) |
| MST stream enable | kept (`vreg:1696-1699`; `990:1509-1515` reports link loss after a stop that clears it) | cleared |

Idea (inference): a frame cut in the middle leaves data in the DECON2 / DPIF / LH path, so the next start is
misaligned (shift, underflow). It would fit artifact 40's good/bad alternation and "survives a link reset".
It does not explain an underflow on the first start after boot.

**H2. Start order (`vid_late=3`).** Vendor: stream and `VIDEO_EN` (`s_stream(1)` at `X/decon_core.c:560`, called from `:630`), then DECON init
(`:640`), windows, and only then `decon_reg_start()` (`:2388`): LH power, `EN|EN_F`, shadow request
(`X/decon_reg.c:1788-1808`). `990:1857`, `:1896-1904` is the same. No old value did this: `vid_late=0` (`dp.c:2342`) powers LH
**before** DECON2 is stopped, soft-reset and programmed; 1 and 2 enable video after RUN. Caveat: 9820
(`exynos9820-dp.c:648-667`, then `exynos9820-decon-kms.c:697-700`) powers LH before DECON setup, like our 0, so this is not proven.

**H3. Memory clock.** Vendor holds MIF at 1352 MHz or more for DP below 500 MHz pixel clock (`X/bts.c:1006-1012`,
under `CONFIG_DECON_BTS_LEGACY`); we set nothing. Against it: a per-start good/bad state is an odd shape for a
bandwidth shortage. No module lever; test with `decon bg` (no DMA).

**H4 (not implemented). DPU clock gating.** Vendor clears auto clock gating and QACTIVE in `CLOCK_CON` at init
(`X/decon_reg.c:192-199`, `:1715`); 990/9820 do the same. It is written through DECON id 0 (the live panel block,
which our write guard refuses). Address not verified against the DT; follow-up only.

## New parameters (`dp.c` only; 0644)

| Parameter | Values |
|---|---|
| `vid_late` | 0 (default), 1, 2 as before; **3** = stream on, DECON2 setup, LH, DECON2 enable (vendor) |
| `stop_mode` | **0** (default) old stop; **1** = per-frame off, LH off, video off, DECON2 SRESET, MST left set (`restore` clears it) |

New log lines: `decon: start vid_late=N stop_mode=N` per attempt; with `stop_mode=1` `DECON2 stopped (per frame)`,
`per-frame stop timed out, instant off`, `LH_PWR_ON status=0 after off`, `SRESET after stop did not clear`.

Mismatch: the task brief says `vid_late` defaults to 1; the source and artifact 40 (slice 2) say 0.

**Functions changed (for the merge):** `decon_stop()` (`dp.c:1842`), `decon_shutdown()` (`:1868`), `decon_video_on()`
(`:1951`), `decon_start_once()` (`:2288`), `cmd_restore()` (`:2680`), plus the parameter block and one new static `mst_kept` above `decon_video_on()`. No interrupt
handler or `decon_start()` change.

## Build

`out/extmods-underflow/` (`SHA256SUMS`, logs), <build-host> `~/s21Ultra/dp-underflow/`, `KDIR=src/wt-idle-pmu`,
`O=build/v103-merged4-hs`, `W=1`: both rc=0, 0 warnings. vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload
aarch64`, equal to `extmods-retry/p3s_dp.ko`. `p3s_dpkms.ko` is byte-identical to `extmods-retry/`.
**The other worker's vblank hook is not in this build**; rebuild after merging.

| File | sha256 |
|---|---|
| `p3s_dp.ko` | `2fbffef867ae3a690c9baadc088d155efe365e41b00074ab3d5879cecc9e8d2e` |
| `p3s_dpkms.ko` | `1505f7ac9d2fcc32cfe2287f01514ce7651d47b9b6f53c90cc41131404d32197` |

## On-phone test (lead; merged4, watchdog loaded, monitor replugged after boot)

```sh
sha256sum p3s_dp.ko p3s_dpkms.ko
insmod p3s_dp.ko sbu_sel=0 pn_inv=1 start_retries=0 vid_late=0 stop_mode=0
insmod p3s_dpkms.ko backend=decon2        # start niri
P=/sys/module/p3s_dp/parameters
# one block: set, discard one cycle, then 20 starts
echo 0 > $P/vid_late; echo 0 > $P/stop_mode
for i in $(seq 21); do niri msg output DP-1 off; sleep 6; niri msg output DP-1 on; sleep 6; done
dmesg | grep -E 'decon: start vid_late|FIFO underflow persists|start retry|per-frame stop|SRESET|LH_PWR_ON|api scanout start'
```

`start_retries=0` makes each on/off one attempt, so the rate is visible. Count `persists` per block, note the
picture (shifted or not) per start, and record the very first start after insmod separately.

**Before block A**, read `cat /sys/module/p3s_dp/parameters/vid_late` on the setup that shows the bug, or take it
from its load line. The source default is 0, but the failures in `phase-10restarts.dmesg` were at `vid_late=1`
(artifact 40) and no rate has been measured at 0. If the bad setup uses 1, run A and B with `vid_late=1`.

| Block | `vid_late` | `stop_mode` | Question |
|---|---|---|---|
| A | as found (default 0) | 0 | baseline (about 50 % bad at 1) |
| B | same as A | 1 | H1 alone |
| C | 3 | 0 | H2 alone |
| D | 3 | 1 | both, the full vendor sequence |

* 0 `persists` in 20 where A has several: confirms that variant. Repeat the best block once, then run A again so
  drift is not taken for an effect.
* B about equal to A: H1 is dead. C about equal to A: H2 is dead.
* Good block: then confirm with `start_retries=2` that there is no `start retry` in 20 starts and after a replug.
* Stop and report: `did not reach RUN`, `DECON2 still running`, `per-frame stop timed out`, no signal, `link lost`, hang.

**H3 (only if A-D all underflow).** `niri msg output DP-1 off`, then 20 times
`/root/dp/stage.sh decon bg 000000; sleep 2; /root/dp/stage.sh decon off; sleep 2`. `persists` here (no memory
reads) kills MIF as the cause; zero in 20 makes MIF/DMA the next suspect. `decon bg` has no window; the vendor warns
DECON should not start without one (`X/decon_core.c`, comment above `decon_reg_start`), so no RUN means no verdict.

**Also worth one reading:** run `/root/dp/stage.sh decon stat` twice, 10 s apart, during a picture. The second prints
`fps`; anything far from 60.000 points at the pixel clock or M/N instead.

## Not verified

- Nothing ran on the phone. Neither variant is known to help.
- `stop_mode=1`: whether per-frame off completes here, and DECON2 SRESET right after a stop.
- `per-frame` stop is also used by `decon_init()` on an already stopped DECON2 (it returns at once).
- Changing `stop_mode` takes effect on the next stop; `MST` handling follows the value at each start. The first
  `stop_mode=1` stop after a `stop_mode=0` start still clears MST through the undo table: hence the discarded cycle.
- A retrain after `link lost` with MST still set: the clear is only in `cmd_restore()` and `video_stop()`.

## Next action (lead)

Copy the vendor DECON files into `dp/ref/vendor/` (not this worker's to write). sha256:

| File | sha256 |
|---|---|
| `decon_reg.c` | `f4884cabcf11401c2172a36fef6ec6899e390873b135d926cf1090503b365a86` |
| `regs-decon.h` | `528eeb1b85c267fbe04103813c0e91fb00edb4fbe62e3f8784c4f8eb359883c6` |
| `decon_core.c` | `04aeb13d0ab0e1975375c65a9f35458ecadd74e50d9900cf8d5c585db6e15d43` |
| `bts.c` | `7219e6e2d570ccb6cb124d240bfa0c754b23cb4e5afc0923c3e8105d9a4504ab` |
