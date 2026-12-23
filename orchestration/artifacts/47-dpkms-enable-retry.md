# 47. p3s_dpkms: retry the backend after a failed start

Plan: `plans/dpkms-enable-retry.md`. **Built, not loaded or run. The phone was not contacted** (so the failure log
named in the plan was not read).

## Where the `-5` was dropped
`p3s_crtc_atomic_enable()` in `dp/p3s_dpkms/drv.c`. The `atomic_enable` hook returns `void`: the error from
`ops->enable()` was logged (`backend enable failed: -5`), `enabled` was set false, and the CRTC stayed active.

## Change (`dp/p3s_dpkms/drv.c` only)

| Line | Change |
|---|---|
| 49-50 | `P3S_RETRIES` = 5; delays 1, 2, 4, 4, 4 s (the plan's 1, 2, 4, then capped) |
| 70-81 | New fields: `lock`, `retry` (delayed work), `mode`, `crtc_on`, `tries`. `enabled` renamed to `backend_running` |
| 95-135 | `p3s_retry_schedule()`, `p3s_retry_work()`. Each try logs `backend retry N/5: ret`. Stops on success, CRTC off, connector `disconnected` (`sink gone, giving up`) or 5 tries (`backend still not running, giving up`) |
| 173-177 | Comment only (see below) |
| 275-300 | `atomic_enable`: saves the mode, sets `crtc_on`, on failure schedules the retry |
| 304-321 | `atomic_disable`: clears `crtc_on`, `cancel_delayed_work_sync()`, then stops the backend if running |
| 490-491 | Init of work and mutex (`drmm_mutex_init`) |
| 542 | `p3s_remove()`: cancel again after `drm_atomic_helper_shutdown()`, in case that commit failed |

`backend_decon2.c`, `p3s_dpkms.h`, `p3s_dp.c` are unchanged. `p3s_decon2_enable()` can be called again after a
failed start: `p3s_dp_scanout_start()` has already stopped everything.

### Plan step 3: no code change in the update path
The plan assumes each flip programs the backend with the new buffer. This driver does not: `p3s_plane_atomic_update()`
copies damage into one fixed scanout buffer, `flush` is `wmb()` (decon2), and flip events come from the fake vblank.
So the buffer itself holds the latest frame and flips complete as before. Skipping the copy would leave the buffer
stale for damage-only updates, and keeping a framebuffer for the worker is not needed. `backend_running` therefore
gates only enable and disable.

## Locking
One new mutex, `p->lock`, covers `ops->enable()`, `ops->disable()`, `crtc_on`, `backend_running`, `tries`, `mode`.
- The work takes `drm_dev_enter()` and `p->lock`, no modeset lock. `atomic_disable` can run with modeset locks held
  and waits for the work, so a modeset lock in the work could deadlock.
- `atomic_disable` drops `p->lock` before `cancel_delayed_work_sync()`, since the work takes it. `crtc_on = false`
  is set first, so a work that gets the lock in between does nothing.
- Only `atomic_enable` and the work itself schedule the work, and the work only while `crtc_on`.
- The plane update does not take the lock, so flips do not stall during a retry.
- Everything here is process context (commit tail, workqueue); nothing sleeps in atomic context.

Not covered, same as before this change: the connector poll (`p3s_decon2_detect()`) reads `d->scanning` and
`d->touched` without a lock and may call `p3s_dp_restore()` when Type-C shows no sink. `p3s_dp` calls are serialised
by its own lock, so during a retry I expect at worst a failed try; if Type-C drops the sink exactly while a start
succeeds, the restore could stop it. The work makes this window slightly more reachable.

Two consequences:
- Output off, a modeset and `rmmod` wait in `cancel_delayed_work_sync()` for a try in progress, with modeset locks
  held. A try is a link check or retrain plus up to three `p3s_dp` starts, so this may be seconds; not measured.
- Every error is retried, including `-EBUSY` when DECON2 did not stop after a bad start. That gives five harmless but
  noisy tries.

## Build
<build-host>, fresh `~/s21Ultra/dp-retry/` (copies of the laptop sources), `KDIR=src/wt-idle-pmu`,
`O=build/v103-merged4-hs`, `W=1`. Both rc=0, 0 lines matching `warning`. `checkpatch.pl --strict` on `drv.c`:
0 errors, 0 warnings, 0 checks. The laptop sources matched `dp-merged4/` by sha256 before the change.

| File | sha256 |
|---|---|
| `out/extmods-retry/p3s_dp.ko` (identical to merged4's) | `c24fb74779575fd0a6951fed14d51a387d1b648ba86b650d17e9983f8dea4c67` |
| `out/extmods-retry/p3s_dpkms.ko` | `1505f7ac9d2fcc32cfe2287f01514ce7651d47b9b6f53c90cc41131404d32197` |

vermagic of both equals `out/extmods-merged4/p3s_dpkms.ko`: `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`.
Older builds have the same vermagic, so check sha256. Lines appended to `out/SHA256SUMS`; `sha256sum -c` passes.
Logs: `out/extmods-retry/build-*.log`. These are merged4 builds; they were not built against merged5.

## Not verified without the phone
- Anything at run time, including that a retry after a real underflow failure gives a picture.
- That 5 tries over about 15 s (plus the duration of each try) is long enough.
- That connector status stays `connected` after a failed start. If it reads `disconnected` at a retry, retries end
  and do not restart on reconnect; recovery then depends on the compositor reacting to the hotplug.
- After 5 failed tries only an output off/on (or new modeset) recovers.

## Test steps on the phone (lead; merged4 booted)
1. Check the sha256 of both files after copying. Stop the compositor, unload the old modules (reboot if `rmmod`
   says "in use"), then `insmod p3s_dp.ko sbu_sel=0 pn_inv=1` and `insmod p3s_dpkms.ko backend=decon2`.
   Watch with `journalctl -k -f | grep -E 'p3s|decon|api '`.
2. Normal start: start the compositor. Expect a picture, `api scanout start: 0`, no `backend retry` line.
3. Forced failure and recovery: turn the output off, `echo 2 > /sys/module/p3s_dp/parameters/vid_late`, turn it
   on. Expect `-5` and `backend enable failed: -5, will retry` (artifact 40: `vid_late=2` always persisted; if it
   no longer does, this step cannot force the failure). Then run
   `echo 0 > /sys/module/p3s_dp/parameters/vid_late`, as soon as the `will retry` line appears (tries come about
   1, 3, 7, 11 and 15 s after the failure, plus each try's own duration). Expect `backend retry N/5: 0` and a picture showing current
   content, with no output off/on. The compositor must stay responsive meanwhile.
4. Exhaustion: repeat with `vid_late=2` left set. Expect five `backend retry` lines, then `giving up`, and no
   further tries. Then `echo 0`, output off/on: picture.
5. Off while a retry is pending: `vid_late=2`, output on, output off within a few seconds. Expect no `backend retry`
   after the off (a try already running may finish first), no hang.
6. Unplug while a retry is pending: expect `sink gone, giving up`, a failing try, or the compositor disabling the
   output; no hang or oops. Replug with `vid_late=0`: picture.
7. Unload with a retry pending: `vid_late=2`, output on, stop the compositor, `rmmod p3s_dpkms`. No oops in the
   following 20 s. If `rmmod` says "in use" (below), this step cannot run: record that.
8. Restore `echo 0 > /sys/module/p3s_dp/parameters/vid_late`.

## `rmmod p3s_dpkms` "in use" with no process on the card (not chased)
From reading the source (`src/wt-v103`), not observed. Module references come from:
- an open DRM file (`fops_get` in `drm_stub_open()`), which stays while any mmap of it exists, even after `close()`;
- an exported dma-buf (`drm_gem_prime_export()` sets `.owner` to the driver's fops owner): it outlives the card fd
  if any process still holds the buffer fd or a mapping. **My first suspect**, unproven;
- `systemd-logind`, which holds its own fd on the card for compositors using libseat/logind (artifact 45);
- userspace opening an fbdev node, only with `fbdev=1` (default off).

To tell them apart when it happens: `cat /sys/module/p3s_dpkms/refcnt`; `grep -l /dev/dri /proc/[0-9]*/maps`;
as root `ls -l /proc/[0-9]*/fd 2>/dev/null | grep dri/card`;
`find /proc/[0-9]*/fd -lname '*dmabuf*'`; `cat /sys/kernel/debug/dma_buf/bufinfo` (exporter shows as `drm`).
