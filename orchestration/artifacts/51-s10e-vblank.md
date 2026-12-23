# 51. p3s_dpkms: real vblank from the DECON2 frame start interrupt

**Built, not loaded or run. The phone was not contacted.**

## Mismatch with the task and earlier notes
`p3s_dp.c` has **no interrupt handler** (no `request_irq`). "sst1 int0: vsync" and "dma irq: frame done" are pending
bits that `decon_report()` polls in process context. `decon2_init` also leaves `INT_EN` (0x060) unwritten. So nothing
existed to hook. The interrupt is requested in `dp/p3s_dpkms/backend_decon2.c`; **`p3s_dp.c` and `p3s_dp.h` are not
changed (0 lines to merge).**

## How it works
- IRQ: GIC SPI **256** (`INTREQ__DPUB_DECON2_FRAME_START`, vendor header
  `xfwdrev/android_kernel_samsung_ex2100:include/dt-bindings/interrupt-controller/exynos2100.h`; 255 frame done,
  254 extra). The same header gives DECON0 249/250, which t2s measured. Mapped with `irq_create_of_mapping()` on the
  `arm,gic-v3` node (the module has no DT node). No `exynos2100*` DT file in `wt-idle-pmu` claims SPI 254-256.
- Registers: `INT_EN` 0x060 = bit 0 | bit 12, `INT_PEND` 0x070 bit 12, write 1 to clear (cal_2100 `regs-decon.h`).
- Sequencing as in the S10e `exynos9820-decon-kms.c` (pulpoff/linux-beyond0lte): frame start is vblank; the flip
  event is armed in CRTC `atomic_flush`, or sent at once if `drm_crtc_vblank_get()` fails. Only the plumbing was
  taken, no register numbers. Frame start was chosen over frame done to match that driver.
- On after each successful `enable()` (commit tail or retry work), off before `disable()`.
  `drm_crtc_vblank_on/off` in `drv.c`. The dummy backend never calls `drm_vblank_init()` and behaves as before.
- `enable_vblank`/`disable_vblank` do nothing: the interrupt stays on for the whole scanout.

## Choices a reviewer may reject
- `p3s_dpkms` now writes DECON2 `INT_EN`/`INT_PEND` itself, through a second `ioremap`, outside `p3s_dp`'s lock and
  undo table. The alternative is an exported hook in `p3s_dp.c`.
  - p3s_dp debugfs `decon stat` clears `INT_PEND` and can swallow one frame start (harmless).
  - debugfs `restore` during scanout, then output off: `decon2_vblank_stop()` still writes DECON2. If the block is
    gated by then, the access could hang. I expect it stays powered (the panel uses the same DPU domain), untested.
- Difference from the S10e DP path: its ISR (`decon2_irq`, line 825) calls `drm_crtc_handle_vblank()` and holds the
  flip event (`dp_event`) until `SHADOW_REG_UPDATE_REQ` shows DECON2 latched the new buffer. Not copied: this driver
  has one fixed buffer and no per-flip shadow update, so a plain armed event is used. Artifact 50's "flip-done on
  latch" therefore does not apply. Their DECON2 frame start is SPI 195 (9820), mapped from the GIC the same way.

## Safety (each untested)
- **Liveness check:** `enable()` waits up to 100 ms for 2 interrupts. If none: `no frame interrupt (...), no vblank`,
  interrupt off, events sent at once as before. A wrong SPI number therefore does not stall the compositor.
- **Watchdog:** a 50 ms timer reports a vblank if no interrupt arrived since its last run (p3s_dp debugfs
  `decon off`, or the interrupt dying). Flips then pace at roughly 10-20 per second instead of timing out.
- **Storm cut-out:** more than 50 interrupts in one jiffy: `INT_EN` = 0, line disabled until the module reloads.
- Backend not running (retry pending): vblank is off, events are immediate.
- The handler does `readl`/`writel`, `drm_crtc_handle_vblank()` and at most one `dev_err`; nothing sleeps.
  The `msleep`, `timer_delete_sync` and `disable_irq` calls are in process context.

## Build
<build-host> `~/s21Ultra/dp-vblank/`, `KDIR=src/wt-idle-pmu`, `O=build/v103-merged4-hs`, `W=1`: both rc=0, 0 warnings or
errors. `checkpatch.pl --strict`: `drv.c` and `p3s_dpkms.h` clean; `backend_decon2.c` 4 warnings and 1 check, on
lines that were already there (`wmb()` without comment, one long line). vermagic of both equals
`out/extmods-retry/p3s_dpkms.ko`: `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`.

| File in `out/extmods-vblank/` | sha256 |
|---|---|
| `p3s_dp.ko` | `c24fb74779575fd0a6951fed14d51a387d1b648ba86b650d17e9983f8dea4c67` |
| `p3s_dpkms.ko` | `f23ed77dcdcdf85b12b6514b562e1f8df1350d684590d33772f9dfdaaa4be99d` |

`p3s_dp.ko` is **built from the `dp-retry` baseline source, not from the laptop's `p3s_dp.c`**, which another worker
is editing; it is identical to `out/extmods-retry/p3s_dp.ko`. After that work merges, rebuild `p3s_dp.ko`
(`p3s_dpkms.ko` needs a rebuild only if the exports in `p3s_dp.h` change).

## Not verified
- That SPI 256 is DECON2 frame start on p3s, that `INT_EN` as written raises it, and that the W1C ack drops the line.
- That the GIC line is open to the non-secure kernel.
- DRM behaviour at run time (no lockdep or WARN check), including modeset, retry and unload paths.
- Tearing: the CPU copy into the single buffer is not synchronised to the frame. Pacing is fixed, tearing is not.

## On-phone test
1. Check both sha256, then `insmod p3s_dp.ko sbu_sel=0 pn_inv=1`, `insmod p3s_dpkms.ko backend=decon2`; have the
   watchdog armed and `journalctl -k -f` open. Start the compositor.
2. Expect `decon2: vblank from irq N`, and no `no frame interrupt` or `interrupt storm` line.
3. `grep p3s-decon2 /proc/interrupts; sleep 10; grep p3s-decon2 /proc/interrupts`: rise of about 600 (60/s).
4. Flip rate: run an animating client with `WAYLAND_DEBUG=1` or a frame-rate client, or stop the compositor and run
   `modetest -M p3s-dpkms -s <connector>:1920x1080 -v`: about `freq: 60.00Hz`. Today it runs unthrottled.
   **The step that proves it:** 60 flips/s together with the rising IRQ count. 10-20/s means the watchdog, not the
   interrupt, is pacing.
5. Vblank counter: `drm_info`/`modetest` vblank sequence or `drmWaitVBlank` advancing by 60/s. Core DRM has no
   standard debugfs file for the count; `ls /sys/kernel/debug/dri/*/crtc-0/` to see what this kernel offers.
6. Output off/on, compositor restart, `rmmod p3s_dpkms`: no WARN, no hang. After off, the IRQ count stops.
7. Retry path (artifact 47 step 3, `vid_late=2`): flips keep completing while retries are pending; after recovery the
   `vblank from irq` line appears.
8. Watchdog (optional, last): `decon off` through p3s_dp debugfs while the compositor runs: it must not freeze.
   One "vblank wait timed out" WARN is possible here: the first watchdog vblank can come 50-100 ms late, at the
   edge of `drm_atomic_helper_wait_for_vblanks()`'s 100 ms limit.
