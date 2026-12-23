# 56. DP merge 1: vendor stop order by default, plus DECON2 vblank with an off switch

**Built, not loaded or run. The phone was not contacted.** `p3s_dp.ko` and `p3s_dpkms.ko` in `out/extmods-merge1/`.

## Changes

| File:line | Change |
|---|---|
| `dp/p3s_dp/p3s_dp.c:128`, `:130` | `vid_late` default 0 -> 1; description carries the measured underflow counts |
| `dp/p3s_dp/p3s_dp.c:132`, `:134` | `stop_mode` default 0 -> 1; same |
| `dp/p3s_dpkms/drv.c:63-65` | new parameter `vblank` (bool, 0444, default 1) |
| `dp/p3s_dpkms/drv.c:510` | `drm_vblank_init()` only if `vblank` |
| `dp/p3s_dpkms/drv.c:566` | passed to the backend before `ops->init` |
| `dp/p3s_dpkms/p3s_dpkms.h:97` | `bool vblank` in `struct p3s_backend` |
| `dp/p3s_dpkms/backend_decon2.c:328-331` | `vblank=0`: no ioremap, no IRQ mapping, no `request_irq`; logs `decon2: vblank=0, no frame interrupt` |

With `vblank=0` the commit tail sends flip events at once again (`drm_atomic_helper_fake_vblank()`), as in `extmods-retry`.

Measured on the phone on 2026-12-23 (from the task, 20 on/off cycles per variant, one attempt each):

| `vid_late` | `stop_mode` | underflows |
|---|---|---|
| 1 | 0 | 9/16 and 7/10 |
| 1 | 1 | 0/16 |
| 3 | 0 | 11/16 |
| 3 | 1 | 16/16 |

## Vblank against the new stop path (source review; no fix was needed)

**2a. Interrupt off before the SRESET: yes.** `p3s_decon2_disable()` calls `decon2_vblank_stop()`
(`backend_decon2.c:502`) before `p3s_dp_scanout_stop()` (`:503`). The stop (`:231-240`) deletes the watchdog, writes
`INT_EN`=0, calls `disable_irq()` (waits for a running handler) and acks `INT_PEND`. `p3s_decon2_fini()` does the
same (`:340`, then restore at `:342`). The other SRESETs run with the interrupt never yet enabled for that start:
`decon_init()` (`p3s_dp.c:2037`), the start retry (`:2436`) and the failed-start cleanup in
`p3s_dp_scanout_start()`.

**2b. Re-enabled after every start: yes.** `p3s_decon2_enable()` calls `decon2_vblank_start()`
(`backend_decon2.c:493`) after each successful `p3s_dp_scanout_start()`, which rewrites `INT_EN` (`:254`). Both the
commit (`drv.c:314`) and the retry work (`drv.c:143`) go through it. `p3s_dp`'s own start retries finish inside
`scanout_start`, so they come first. `decon2_init[]` (`p3s_dp.c:2007`) does not write 0x060.

**2c. Vblank off before the backend stop: yes.** `p3s_crtc_atomic_disable()` calls `drm_crtc_vblank_off()`
(`drv.c:343`), which sends an armed flip event, before `ops->disable()` (`drv.c:347`). `atomic_flush` sends events
at once while vblank is off.

The connector poll cannot reset DECON2 under a running scanout: `p3s_dp_sink_probe()` leaves before any AUX work or
`cmd_restore()` unless `api_idle()` (`p3s_dp.c:2905`), and detect's own restore requires `!d->scanning`
(`backend_decon2.c:409`).
`p3s_dp_get_edid()` and `p3s_dp_link_up()` also reach `cmd_restore()` only when idle.

## Remaining risks (not changed)
- `p3s_dp` debugfs `decon off` or `restore` by hand during a scanout resets DECON2 with the interrupt still enabled
  at the GIC. I expect no more interrupts (reset clears `INT_EN`; not verified); the watchdog paces flips. The later
  `decon2_vblank_stop()` then writes a stopped DECON2; if the block were gated, that access could hang.
- Detect's restore can still race the gap in `enable()` before `d->scanning` is set, if Type-C drops the sink just
  then (artifact 47; older than this merge).
- `disable_vblank`/`enable_vblank` are empty: the interrupt runs for the whole scanout.

## Build
<build-host> `~/s21Ultra/dp-merge1/`, `KDIR=src/wt-idle-pmu`, `O=build/v103-merged4-hs`, `W=1`: both rc=0, 0 lines
matching `warning`. vermagic of both equals `out/extmods-retry/p3s_dp.ko`:
`7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`. The compile commands of `p3s_dp.o` and `drv.o` are identical to
`dp-retry`'s apart from the directory. The input `p3s_dp.c` matched artifact 54's source sha256. Built against the merged4 output only, not merged5.
`checkpatch.pl --strict`: `drv.c`, `p3s_dpkms.h` clean; `backend_decon2.c` (4 warnings, 1 check) and `p3s_dp.c`
(5 warnings, 4 checks) have the same totals as the inputs.

| File in `out/extmods-merge1/` | sha256 |
|---|---|
| `p3s_dp.ko` | `79230212bb89c9654c59377f8d2a6c2c84a8fca1b85b3a5e28a7194eab37dd18` |
| `p3s_dpkms.ko` | `6dc8ccc0ab455c202a2325e4c79b18de2d0464edc5444f7d7a0d42c14856569d` |

## Load (lead)

```sh
sha256sum p3s_dp.ko p3s_dpkms.ko
insmod p3s_dp.ko sbu_sel=0
insmod p3s_dpkms.ko backend=decon2            # add vblank=0 if the interrupt misbehaves
```

Changing `vblank` needs `rmmod p3s_dpkms` and a new `insmod`.

## On-phone checks
Have the watchdog armed and `journalctl -k -f` open: SPI 256 as DECON2 frame start is still untested.

1. `cat /sys/module/p3s_dp/parameters/{vid_late,stop_mode}`: `1`, `1`.
2. `grep p3s-decon2-vblank /proc/interrupts; sleep 10; grep p3s-decon2-vblank /proc/interrupts`: with the output on,
   a rise of about 600 (60/s, sum over CPUs); with it off, no rise. With `vblank=0` there is no such line.
3. 20 cycles of output off/on, then check dmesg.

**Expected:** `decon: start vid_late=1 stop_mode=1`, `api scanout start: 0`, `decon2: vblank from irq N` on each
start; `decon: LH_PWR_ON status=0 after off`, `api scanout stop: 0` on each stop. `decon: DECON2 stopped (per frame)`
appears on each stop and also on each start (`decon_init()` stops first): twice per off/on cycle.
`sst1 int0 during start ... (underflow 1)` appears on good starts too and means nothing by itself.

**Should not appear:** `FIFO underflow persists`, `start retry`, `per-frame stop timed out`,
`DECON2 SRESET after stop did not clear`, `DECON2 SRESET did not clear`, `did not reach RUN`,
`DECON2 still running`, `DECON2 did not stop`, `backend enable failed`, `no frame interrupt`, `interrupt storm`,
`cannot map the frame interrupt`, `request_irq`, any oops or `WARNING:`.

`no frame interrupt` or `interrupt storm`: the picture should stay, without vblank; reload with `vblank=0` and report.

4. Flip rate with an animating client or `modetest -M p3s-dpkms -s <connector>:1920x1080 -v` (compositor stopped):
   about 60 Hz together with the rising count. 10-20 Hz means the watchdog is pacing, not the interrupt. With
   `vblank=0`, flips are unthrottled.
