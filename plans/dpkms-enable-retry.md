# p3s_dpkms: recover when the backend start fails

## Problem (seen 2026-12-23, Denial desk-mode trial)
`p3s_dp` sometimes fails to start the picture stream (FIFO underflow, 2 retries, then
`api scanout start: -5` and `[drm] *ERROR* backend enable failed: -5`).
After that failure the DRM CRTC still counts as active, so:
- the compositor (Denial) keeps flipping into a dead output: monitor shows "no signal";
- a new compositor session does no modeset (state already "active"), so the backend is never started again;
- only an explicit output off/on (as `niri msg output DP-1 off/on` does) recovers it;
- `rmmod p3s_dpkms` reported "in use" (refcount 1) with no process holding the card. Find out why if cheap; report, do not chase it.

Kernel log of the failure: on the phone, `journalctl -b -k --since "00:21:30" --until "00:24:00"` (boot of 2026-12-23 00:00 UTC), if the phone is reachable. Do not otherwise touch the phone.

## Goal
A compositor that never cycles the output still gets a picture after a failed start.

## Files
- `dp/p3s_dpkms/drv.c`, `dp/p3s_dpkms/backend_decon2.c` (KMS side)
- `dp/p3s_dp/p3s_dp.c` (`p3s_dp_scanout_start()`, `decon_start()`): read only unless a change is needed
- Build: same way as `out/extmods-merged4/` was built (see `orchestration/artifacts/36-merged-kernel.md` and `40-dp-phase.md`; build host <build-host> container, see memory `build-host-<build-host>.md`).

## Steps
1. Read the enable path in `drv.c`/`backend_decon2.c`. Record where the `-5` is dropped.
2. Keep a `backend_running` flag. When enable fails, leave it false and schedule a delayed work that retries the backend start (suggest 1 s, 2 s, 4 s; stop after 5 tries or when the CRTC is disabled or the connector is gone). Log each try in the existing `p3s_dp`/`p3s-dpkms` style.
3. In the atomic update / page-flip path: if the CRTC is active and `backend_running` is false, do not program the backend with the new buffer; just remember the latest framebuffer so a later successful start shows it. Flips must still complete (send the event) so the compositor does not stall.
4. In atomic disable: cancel the delayed work synchronously before stopping the backend. On module unload too.
5. Locking: the retry work and the commit path must not race on backend start/stop; reuse the driver's existing lock or add one mutex. Say which.
6. Build `p3s_dp.ko` and `p3s_dpkms.ko` for the merged4 kernel into `out/extmods-retry/`, add sha256 lines to `out/SHA256SUMS`.

## Checks
- Both modules build with no new warnings; `modinfo` vermagic equals that of `out/extmods-merged4/p3s_dpkms.ko`.
- No sleeping call in atomic context (the retry runs from a workqueue).
- Write `orchestration/artifacts/47-dpkms-enable-retry.md`: what changed (file:line), the reasoning for the locking, what could not be verified without the phone, and the exact on-phone test steps.

## Not in scope
The root cause of the underflow. Installing anything on the phone. Changes to the kernel image.

Budget: about 60 tool calls. If you pass it, stop and report what is left.
