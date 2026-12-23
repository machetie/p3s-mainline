# 34. DP scanout slice 2: `decon fbat`, `decon ram`, `decon flip`, fps and error bits

Implements slice 2 of artifact 27. **Built, not run on hardware.** Code: `dp/p3s_dp/p3s_dp.c`.

Module: `dp/p3s_dp/wd/p3s_dp.ko`, sha256 `769a8b5366e644324338ca14781b85a32a31d13d04b33963d5e85d2de3e93591`.
Built on <build-host>, `build/v103-extdisp-wd-hs`, `W=1`: exit 0, 0 warnings.

## Commands (all arguments hex)

| Command | Effect |
|---|---|
| `decon fbat <base> <w> <h> <stride_px> [win ch fmt khz]` | scan out a physical buffer, top left, clipped to 1920x1080, centred. Defaults `0 2 4 24414` |
| `decon ram [w h]` | test pattern in `alloc_pages` memory, default `400 400` (1024x1024), at most 4 MiB, window 0, channel 2, XRGB |
| `decon flip <base>` | while running: shadow base `+440/+444`, shadow SRC_SIZE `+410` (same stride), shadow request for that window only |
| `decon stat` | adds fps since the previous report (or start), named error bits, shadow and current base. **Now writes**: clears the latched bits it reports |
| `decon off` / `restore` | as before, then frees the `ram` buffer (only after DECON2 stopped; on a stop timeout it stays allocated) |

- `fbat`/`flip` refuse: base below `80000000` or not 16-byte aligned, end at or above 4 GiB, w or h below 16,
  w above stride, stride or h above `3fff`. Nothing else about the address is checked. Each logs
  `decon: DMA WILL READ <first>-<last>` before any write.
- A 1920x1080 source maps 1:1: window `0,0`-`1919,1079`. `decon fb` writes the same values as slice 1.
- `fbat` and `ram` use a **dark magenta** (`400040`) background, so a black buffer is still a visible rectangle.
- The owner gate, DECON2-only resets and the undo table are unchanged. Flips do not grow the undo table.
- `ram` memory: `GFP_KERNEL | GFP_DMA32`, filled through the cached mapping, then `dma_map_page(DMA_TO_DEVICE)`
  on the module's platform device. That device is not DMA coherent (checked at run time, refused otherwise), so
  the map cleans the cache to the point of coherency, which the DPU reads. It refuses a bounced (non-physical) address.
- Error bit names: DMA irq `19cb2004` bits 16-26 and SST1 `5024/5028` from the vendor headers; DECON `070/074`
  (resource conflict, timeout). The vendor header names no DECON underflow bit; the underflow to watch is SST1
  `MAPI FIFO UNDERFLOW` (and AFIFO under/over). Slice 1's working run had `sst1 int0 = 180`
  (vsync + MAPI underflow) at start; whether it recurs was not visible until now.

## Phone steps (lead, one command at a time, watchdog loaded, pstore confirmed)

`S=/root/dp/stage.sh`. After every step: check the phone panel, and stop on any reset, hang or timeout.

0. `$S restore`, `rmmod p3s_dp`, copy `wd/p3s_dp.ko` and `stage.sh` to `/root/dp/`, check the sha256.
1. `/root/dp/run-b.sh`, expect `train: RESULT OK rate 0x0a lanes 4` and bars; then `$S bistoff`.
2. Control, known memory: `$S decon fb 0 2 4 24414`. Expect the console crop as in slice 1, `DECON2 RUN=1`.
   At start `stream in sync: 0` and `MAPI FIFO UNDERFLOW` may show (slice-1 log had both conditions).
3. `$S decon stat`, wait 60 s, `$S decon stat`. Expect `decon: NN.NNN fps (...)`, `dma irq: frame done`,
   in sync 1. Record the fps (60.000 is nominal at 148500; slice 1 estimated about 60.7).
4. `$S decon off`.
5. **First unproven memory:** `grep -i -B3 -A3 'fb[0-9a-f]\{6\}' /proc/iomem` (note what is there), then
   `$S decon fbat fb200000 5a0 438 5a0`. Expect `DMA WILL READ fb200000-fb7eebff`, a 1440x1080 rectangle.
   `$S decon stat` twice, then `$S decon off`.
6. Full screen, inside the splash: `$S decon fbat fa000000 780 438 780`. Expect a sheared (wrong stride,
   intentionally) image filling the whole 1920x1080 screen with no magenta. `$S decon stat`, `$S decon off`.
   Flip: `$S decon fb 0 2 4 24414`, `$S decon flip fa08ca00` (100 lines down): the console jumps up 100 lines.
   `$S decon stat`, then `$S decon flip fa000000` puts it back, `$S decon off`. Pass = picture moves, frames
   advance, no error bits. Record both `dma base` readbacks (`+040` and `+440`); whether `+040` follows a
   shadow write is not known.
7. **Last, most likely to reset:** `$S decon ram`. Expect `ram buffer 1024x1024 at 0x...`, and centred:
   red top left, green top right, blue bottom left, white bottom right, 1 px yellow border, black diagonal
   from top left to bottom right. `$S decon stat` twice, `$S decon off` (expect `ram buffer freed`).
   Not a verdict on memory: rc -12 = no contiguous block (nothing is logged; retry soon after boot or use
   `decon ram 200 200`); rc -5 = the coherence or bounce check refused; only magenta with no rectangle at all
   points at the window/blend, not at memory. After a `TIMEOUT: DECON2 still running`, the buffer is left
   allocated on purpose: reboot.
8. Only if 7 works: `$S decon ram 780 21c` (1920x540, full width), `$S decon off`.
9. Optional (artifact 27): repeat `decon fb` / `decon off` 10 times.

The magenta background itself has never been run (only orange `bg` and black `fb` exist). Black bars instead
of magenta are not a failure, but then a black buffer cannot be told from the background.

## What the outcomes mean for the KMS driver

| Step (F flip, S full screen, both in 6) | Outcome | Meaning |
|---|---|---|
| 3 | fps 60.00 / about 59.86 / other | pixel clock is 148500 / near 148142 / not what we assume; set the mode clock accordingly |
| 3 | `MAPI FIFO UNDERFLOW` in the second stat | real ongoing underflow; fix clock or DMA QoS values before the driver |
| F | flip works | zero-copy page flips use this path as is |
| F | `shadow request not taken` or picture stops | flip path needs more work; keep shadow copy into one fixed buffer |
| S | whole screen covered | 1920x1080 plane works; otherwise fix geometry before slice 4 |
| 5 | noise, text or changing content, no error bits | DPU reads beyond the splash: the `fb200000` reservation is usable, build the boot image |
| 5 | black rectangle, no error bits | **inconclusive** (memory may really be zero, or reads return zero). Rely on step 7 |
| 5 | `DEADLOCK`, `READ SLAVE ERROR`, `AXI ADDRESS ERROR`, or reset | range not DPU-readable: do not reserve there; scanout must live inside the splash carveout until S2MPU is handled |
| 7 | pattern correct | DPU reads ordinary RAM: KMS can use contiguous page allocations up to 4 MiB; a full 8 MiB 1080p buffer still needs a reservation or a larger max order (smaller buffers need no special region) |
| 7 | red and blue swapped | format code: note it; the driver maps XRGB8888 to the other code |
| 7 | fine pattern with stale blocks or streaks | cache maintenance problem, not access; report before drawing conclusions |
| 7 | black, garbage, error bits or reset | DPU cannot read general RAM: driver B uses only the reservation and copies into it (no zero-copy) |

A working step 5 with a failing step 7 would mean the limit depends on the address (step 7 prints it).

## Risks
- `decon stat` and the report at start now write: they clear the latched bits they print.
- `fbat`/`ram` use a non-zero background, unlike the proven slice-1 `fb` run.
- `ram` pixels carry `ff` in the X byte; the panel buffer used in slice 1 may not have.

## Not verified
Nothing ran on the phone. Error-bit clearing (write 1 to clear) and the flip path are untested on p3s.
The `ram` colours assume XRGB (code 4) behaves as it did with the panel buffer.
