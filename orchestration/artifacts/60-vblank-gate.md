# 60. DECON2 frame interrupt gated by the DRM vblank refcount

**Built, not loaded or run. The phone was not contacted.** Output in `out/extmods-merge2/`.

## Read first: this alone will probably not change the measured idle case
`drm_vblank_put()` re-arms the off timer (`mod_timer`) on every drop of the last reference (`drm_vblank.c:1274-1282`
in `wt-idle-pmu`). A compositor that flips every 2 s never leaves a 5000 ms gap, so vblank stays enabled and the
interrupt stays at 60/s. It stops only about 5 s after the last flip or vblank wait.

To get the gain at that flip rate the delay must be shorter than the flip interval. Options (not applied):
- At runtime: `echo 100 > /sys/module/drm/parameters/vblankoffdelay`, then turn the output off and on.
  `drm_crtc_vblank_on()` reads the value each time. It applies to every DRM device that turns vblank on afterwards.
- In the driver: `drm_crtc_vblank_on_config()` with a per-CRTC `offdelay_ms` in `p3s_vblank_on()`.

`vblank_disable_immediate` is not set: the driver has no hardware vblank counter or scanout position.

## Changes (`dp/p3s_dpkms/`)
| File:line | Change |
|---|---|
| `p3s_dpkms.h:97` | new optional op `vblank_ctrl(be, on)`, atomic context; header comment says so |
| `drv.c:381-397` | `enable_vblank` / `disable_vblank` call it |
| `backend_decon2.c:87` | `spinlock_t lock`, plus `wanted`, `probing` |
| `backend_decon2.c:161` | `decon2_int_apply()`: unmasked only if `irq_on && !stormed && (wanted \|\| probing)` |
| `backend_decon2.c:193` | storm cut-out masks under the lock |
| `backend_decon2.c:216` | watchdog runs and re-arms only while `irq_on && wanted`, else it would still wake 20 times a second |
| `backend_decon2.c:238` | `vblank_ctrl`: store `wanted`; while started, ack stale `INT_PEND`, apply, arm or delete the watchdog |
| `backend_decon2.c:290` | stop: clear `irq_on` and mask under the lock, then `timer_delete_sync`, `disable_irq`, ack |
| `backend_decon2.c:308` | start: `probing` unmasks for the check, then the wanted state is restored |
| `backend_decon2.c:403` | `spin_lock_init` |

`has_vblank()` and the `vblank=0|1` parameter are unchanged. With `vblank=0` no register or timer is touched.
The dummy backend has no `vblank_ctrl`.

## Locking
1. `d->lock` (irqsave) covers `INT_EN`, `irq_on`, `wanted`, `probing`, `stormed`, `irqs_seen`.
2. Order is DRM `vbl_lock`/`vblank_time_lock` -> `d->lock`; `p3s_dpkms_vblank()` is never called with `d->lock` held.
3. Under it only MMIO and non-sync timer calls; `msleep`, `disable_irq`, `timer_delete_sync` are outside.
4. `irq_on` changes only in start/stop (serialised by `p->lock`); the hook touches registers only while it is true.
5. Stop clears `irq_on` first, so neither the hook nor the watchdog can unmask or re-arm afterwards.

## Flip get/put (source review, no change)
`atomic_flush` (`drv.c:369-373`) takes a reference only when it arms the event. The DRM core drops it when the event
is sent at a frame, or in `drm_crtc_vblank_off()` (`drv.c:344`, CRTC disable). If `get` fails (vblank off, backend
not running) the event is sent at once and no reference is held.

## Build
<build-host> `~/s21Ultra/dp-merge2/`: `make -C src/wt-idle-pmu O=build/v103-merged4-hs ARCH=arm64
CROSS_COMPILE=aarch64-linux-gnu- M=<dir> W=1 modules` (absolute paths; `KBUILD_EXTRA_SYMBOLS` for `p3s_dpkms`), both
rc=0, 0 lines matching `warning`. The `savedcmd` compile lines of the four `p3s_dpkms` objects equal merge1's apart
from the directory. `p3s_dp.ko` is byte-identical to merge1. vermagic equals merge1's `p3s_dpkms.ko`:
`7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`. `checkpatch.pl --strict` totals equal merge1's for all three
files. No runtime test exists off the phone.

| File in `out/extmods-merge2/` | sha256 |
|---|---|
| `p3s_dpkms.ko` | `00cc838a1aee05b98521cf052f7efe14d3e4ef555bbff5da4ae56d1b7670ecfc` |
| `p3s_dp.ko` | `79230212bb89c9654c59377f8d2a6c2c84a8fca1b85b3a5e28a7194eab37dd18` |

## Expected on-phone readings
Count with `grep p3s-decon2-vblank /proc/interrupts; sleep 10; grep p3s-decon2-vblank /proc/interrupts`.

| State | Rise in 10 s |
|---|---|
| animating client | about 600 |
| flip every 2 s, delay 5000 ms | about 600 (unchanged from merge1) |
| no flip or vblank wait for over 5 s | 0 |
| flip every 2 s, delay 100 ms (after output off/on) | roughly 30 to 40 (about 6 frames per flip) |
| output off | 0 |

At each start expect `decon2: vblank from irq N`. The check unmasks by itself, so an off/on cycle adds a few counts.
The delay 100 ms row is an estimate. In the idle rows, deep-idle share and compositor CPU should move back towards
86 % and 3 %; not verified. Should not appear: `no frame interrupt`, `interrupt storm`, `vblank wait timed out`,
`flip_done timed out`, any `WARNING:`. Flip rate under animation should stay about 60 Hz; 20 Hz means the watchdog
is pacing instead of the interrupt.

## Risks
- `vblank_ctrl` writes DECON2 registers on every vblank on/off, from atomic context. A p3s_dp debugfs
  `decon off`/`restore` by hand during a scanout (artifact 56) now has more chances to hit a stopped or gated block.
- Untested hardware assumptions: clearing `INT_EN` mid-scanout silences the line, and unmasking gives an interrupt
  within a frame. If not: watchdog pacing (20 Hz) or `vblank wait timed out`.
- Removal edge: if the shutdown commit fails, vblank stays enabled and DRM's off timer could call the hook after
  devres has freed `be->priv`. The hooks were empty before. Not changed.
