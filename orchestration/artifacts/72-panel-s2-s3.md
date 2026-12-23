# 72. Panel KMS slices 2 (frame interrupt count) and 3 (one timed flip)

2026-12-23. **Built only. The phone was not contacted or flashed.** Labels: **V** verified (source, build output or a p3s
reading), **I** inferred, **A** assumed.

## Outputs
| Build | Source snapshot | `p3s_panel_probe.ko` sha256 |
|---|---|---|
| `out/extmods-panel-s2/` | `dp/p3s_panel_probe.panel-s2/` | `1d90bdec3fb49d820b3c8605b49a083e1f3b2cdd83db31678852cb9d917b99e9` |
| `out/extmods-panel-s3/` (includes `irq`) | `dp/p3s_panel_probe/` | `fbfa5d6a91bb32fd6e836e4d0b7b030a77fd1bd6f3d16b4fd489903f876cec23` |

Slice 1 source: `dp/p3s_panel_probe.before-panel-2/`. Frozen s3 copy: `dp/p3s_panel_probe.panel-s3/`. Each source hash equals the
copy built on <build-host>; `nm` finds 0 `flip_` symbols in s2 and 11 in s3 (**V**). Both `.ko` have the same file and module name: check the sha256.
**V:** <build-host>, `src/wt-merged6` + `build/v103-merged6-hs`, `W=1` with no warnings, `checkpatch.pl --strict -f` 0/0/0,
vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, equal to `out/extmods-merged6/p3s_dp.ko`.

## Findings from the slice 1 readings
- **`GLOBAL_CON` 0x113 vs 0x133:** they differ in bit 5 only (**V**). The old gate tested only EN and command mode, so it
  passed. Bit 5 is taken to be the idle status (**A**: the vendor `regs-decon.h` is not on this machine), set in the boot
  log, clear when a frame was in transfer. The gate is now `(value & ~BIT(5)) == 0x113`.
- **`INT_EN` 0x3011:** bits 0, 4, 12, 13. In merged6, `simpledrm.c` and `exynos_dsim_bl.c` write only `TRIG_CON` in
  DECON0, no other in-tree driver names a `19f0....` address and the DT has no SPI 249/250. Out of tree, `p3s_dp` only
  reads DECON0 (its write helper refuses it) and requests no IRQ, `p3s_dpaudio` requests none, `p3s_dpkms` requests only
  SPI 256 (**V**, source grep). So the bootloader left the enables set (**I**), and nothing should own the GIC lines (**I**; test step 0 checks
  it). Bit 4 is probably the "extra" interrupt enable (**A**; t2s clears `INT_PEND` bits 4, 12, 13, **V**).
- **TE rate:** `0x1f4c1f4c -> 0x1f891f89` is `+0x3d` in each 16-bit half in one `msleep(1000)`: 61 counts, so **60 Hz**
  (**V** arithmetic, **I** rate). Do not add the halves: it is one count seen twice, or two counters in step; which half
  means what is **unanswered**: `exynos_dsim_bl.c` reads and prints the word unmasked, and the vendor `regs-decon.h` is not here. `irq` uses the low half. `te_rate` still prints the whole word
  (its `delta 3997757` is `0x003d003d`).

## Every register write
Both `.ko` files write registers only through `reg_write()` (one `writel`).
`grep -nE 'writel|writeb|writew|writeq|iowrite|__raw_write|_toio|memset_io|regmap_write|volatile|reg_write\('` gives, besides
the comment, the definition and its `writel`:
- s2: lines 373 (`INT_PEND`), 441 and 452 (`INT_EN`).
- s3: lines 386 (`INT_PEND`), 454 and 465 (`INT_EN`), 606 (`DMA1+0x40`), 607 (`SHD_REQ`).

| Build | Register | Address | Value | When |
|---|---|---|---|---|
| s2, s3 | `INT_EN` | `0x19f00060` | saved \| `0x3001` | start of an `irq` run, **only if** that differs from saved (with `0x3011`: no write) |
| s2, s3 | `INT_EN` | `0x19f00060` | saved value | end of the run, only if the first write happened |
| s2, s3 | `INT_PEND` | `0x19f00070` | `0x00001000` | each frame start interrupt taken |
| s2, s3 | `INT_PEND` | `0x19f00070` | `0x00002000` | each frame done interrupt taken |
| s3 | `DMA1+0x40` | `0x19cb1040` | buffer physical address | `flip` write |
| s3 | `SHD_REQ` | `0x19f00050` | `0x00000004` | right after it |
| s3 | `DMA1+0x40` | `0x19cb1040` | `0xfa000000` | restore: timer, `rmmod`, failed latch, or the next `flip` write if a buffer was kept |
| s3 | `SHD_REQ` | `0x19f00050` | `0x00000004` | right after it |

No `TRIG_CON`, window, DSC or DSIM write. Outside this module's own code, `request_irq`/`enable_irq` make the GIC driver
configure, unmask and later mask SPI 249/250.

## Behaviour
- Both run files refuse unless the gate passes, simpledrm is bound (held with `device_lock` for the whole operation) and
  the TE counter advances in 100 ms (`-EAGAIN`: panel asleep).
- `irq`: the write blocks for N seconds. No `IRQF_SHARED`: an owned line gives `-EBUSY`. More than 50 interrupts in one
  jiffy on a line disables it. IRQs are freed before the write returns.
- `flip`: the write returns once the pattern has latched; a delayed work restores after N seconds. "Latched" means the
  `SHD_REQ` window 2 bit cleared **and** `DMA1+0x440` reads the address. The plan asked only for the second; the first
  stops a restore from "succeeding" before any latch happened. That the bit clears itself is **I** (`p3s_dp` waits for it
  on DECON2).
- Buffer: **18,432,000 B = 4500 pages (17.6 MiB) in one contiguous run**, 1 MiB aligned (`CONFIG_CMA_ALIGNMENT=8`), from
  the 64 MiB CMA pool, allocated per flip and freed after the restore latched. Failure: `-ENOMEM`, one log line, no
  register write. Enough free `CmaFree` does not guarantee a contiguous run (**I**).
- If the restore does not latch (panel put to sleep mid-run, simpledrm gone) the buffer is kept; `rmmod` leaks it.

Also: after a buffer was leaked the platform device stays registered, so `insmod` fails (`-EEXIST`) until reboot. The
other debugfs files block while an `irq` run holds the device lock. Wait a second after the console returns before the next
`flip`: a write landing exactly as the timer fires would be restored at once.

## Phone test, slice 2 (alone, first)
Preparation as for slice 1: watchdog armed, pstore working, `journalctl -k -f` over SSH, battery above 50 %, compositor
stopped. `D=/sys/kernel/debug/p3s_panel`; `B=/sys/class/backlight/s6e3had-backlight`.
0. `cat /proc/interrupts`: no line with GIC hwirq 281 (SPI 249) or 282 (SPI 250).
1. **Turn the panel on.** In monitor mode it is dark with `bl_power` 4: `cat $B/brightness; echo 0 > $B/bl_power` (set a
   visible brightness). The screen must show the console.
2. `rmmod p3s_panel_probe` if the slice 1 module is loaded; check sha256; `insmod` the s2 `.ko`. `cat $D/gate`: `GATE PASS`.
3. `echo 1 > $D/irq; cat $D/irq`, then `echo 5 > $D/irq; cat $D/irq`.

Expected for 5 s: `ran` about 5000-5100 ms; `te_delta` about 300; `frame_start` and `frame_done` each about `te_delta`,
plus or minus 2 (one of each was already pending before the run); no `STORM`; `latched_base 0xfa000000`; `int_en before
0x00003011 after 0x00003011`; `int_pend before` `0x00003000`; `int_pend after` may be 0, `0x1000`, `0x2000` or `0x3000` (it is read within a
frame of the last ack); a later `cat $D/int_pend` reads `0x3000`.
Screen unchanged; a brightness write during and after works. `rmmod`.

Stop: hang; `STORM`; a count of 0 or 1 with `te_delta` about 300 (report `int_pend`, do not try other SPI numbers);
`-EBUSY` (someone owns the line); `int_en` after differs from before. Counts near 2x or 0.5x `te_delta`: record, report
before slice 3.

## Phone test, slice 3 (after slice 2 passed)
1. Panel on as above (step 1). Look at the phone itself. `insmod` the s3 `.ko`, `cat $D/gate`, `grep Cma /proc/meminfo`.
2. `echo 5 > $D/flip; cat $D/flip` (and again after 5 s).

On the phone's screen, for 5 s: eight equal vertical bars, left to right **red, green, blue, white, cyan, magenta,
yellow, black**; a white border 8 px wide on all four edges (edges may be hidden slightly by the rounded corners); one
straight grey line from the top left corner to the bottom right. Then the console comes back.
In the log: `flip: latched 0x<addr>` (address in `0xac......-0xaf......`), then `flip: latched 0xfa000000`. `cat $D/flip`:
`shown 0x... for 5 s` and `restore 0: splash latched, buffer freed`. Brightness still works. Repeat 10 times; `CmaFree`
returns to its old value; `rmmod` once during a flip: console back, no "leaking" line.

Stop: wrapped, skewed, shifted or black image; wrong bar order; `no latch` (note `latched` and `shd_req` in that line: a
correct `latched` with `shd_req` `0x4` means only the self-clear assumption is wrong); `DMA address is not physical`;
SysMMU/S2MPU fault; hang. After a wrap do not start slice 4: record the `dma1_*` and `dma1_latched_*` files in both states.
`-ENOMEM` is not a hang risk: stop the DP scanout/compositor, retry once, report `CmaFree`.

## Not tested
Nothing has run on the phone. Untried paths: interrupt delivery on SPI 249/250, any DECON0 flip, the allocation beside a
live DP scanout, rmmod during a flip. System suspend during a run is not handled: do not suspend with the module loaded.
