# 79. Panel KMS slice 5: two-pipe refactor, GEM DMA behind `panel=1`

2026-12-23. **Built only. The phone was not contacted.** Plan: `plans/panel-kms.md`, slice 5.
Labels: **V** verified (source or build output), **I** inferred, **A** assumed.

**Not testable with these binaries:** merged7a has no `DRM_GEM_DMA_HELPER`, so the shipped `p3s_dpkms.ko` has no
`panel=1` code. The `panel=1` picture and speed test needs a rebuild against merged8.

## Outputs (`out/extmods-panel-s5/`, `sha256sum -c` passes) (V)
| File | sha256 | |
|---|---|---|
| `p3s_dp.ko` | `fc481e2162b8e7523878d940b2ee5a690f83412080292a909cdeb62d943d7d5c` | identical to merged7a's (artifact 73) |
| `p3s_dpkms.ko` | `ffd931b76d41594ee872539d79e08d101f130f7edd9da66de7ff8be403968652` | new |
| `build.log` | | both modules, clean build |

Both: vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, `.gnu.linkonce.this_module` `0x480` (V).
Source: `src/wt-merged7` with `O=build/v103-merged7a-hs`, `W=1`, 0 warnings; <build-host> copy `s21Ultra/dp-panel-s5/`.
`checkpatch.pl --strict` on `drv.c`: 0/0/0, the same as before. The other sources are unchanged; the snapshot's
`backend_decon2.c` already had 4 warnings and 1 check.
Starting sources matched artifact 73's hashes; `p3s_dp` and `backend_decon2.c` hashes are unchanged (V).
Snapshot: `dp/p3s_dpkms.before-slice5/`. Only `dp/p3s_dpkms/drv.c` changed (new sha256 `1e905746...7baf`).

`panel=1` branch: `drv.o` alone was compiled on <build-host> with `KCFLAGS=-DCONFIG_DRM_GEM_DMA_HELPER=1`, `W=1`, no
warnings; it references `drm_gem_dma_dumb_create`, `drm_gem_dma_prime_import_sg_table` and
`drm_fbdev_dma_driver_fbdev_probe` (V). Compile only: not linked, not run.
The shipped `p3s_dpkms.ko` imports what merged7a's does plus `_printk`, and no DMA helper symbol (V, `nm -u`).

## Diff summary, `drv.c`
| Item | Change |
|---|---|
| `struct p3s_pipe` (new) | `drm` pointer, plane, CRTC, encoder, connector, `be`, `so`, `lock`, `retry`, `mode`, `crtc_on`, `backend_running`, `tries` (moved from `struct p3s_dpkms`) |
| `struct p3s_dpkms` | `drm` and one pipe, `dp` |
| `to_p3s()` | removed; each callback uses `container_of` on its own object |
| `p3s_dpkms_hotplug`, `p3s_dpkms_vblank`, `p3s_vblank_on`, `p3s_retry_schedule`, `p3s_retry_work` | take or find the pipe; same logic |
| plane `atomic_update`/`disable`; CRTC `mode_valid`, `atomic_enable`/`disable`, `enable`/`disable_vblank`; connector `get_modes`, `detect_ctx` | only the lookup of `p` |
| `p3s_plane_atomic_check`, `p3s_crtc_atomic_check`, `p3s_crtc_atomic_flush` | unchanged |
| `p3s_dma_drm_driver`, `p3s_dma_fops` (new, under `#if IS_ENABLED(CONFIG_DRM_GEM_DMA_HELPER)`) | same name, desc, version and features; DMA GEM and fbdev DMA ops |
| `p3s_pipe_crtc_init`, `p3s_pipe_output_init` (new) | the two halves of the old `p3s_modeset_init` |
| `p3s_modeset_init` | mode config, CRTC half, `drm_vblank_init(drm, num_crtc)` under the old condition, output half, reset |
| `p3s_backend_fini`, `p3s_probe`, `p3s_remove` | act on `p->dp`; probe picks the driver by `panel` and appends `, DMA GEM` to its log line |
| `p3s_dpkms_init` | `panel=1` without the helper: `pr_err`, `-EOPNOTSUPP`, before anything is registered |
| `panel` (new) | bool, 0444, default 0 |

For slice 6: add a second `struct p3s_pipe`, call the CRTC half for both before `drm_vblank_init` and add its
condition with `||`. A pipe that never calls `drm_crtc_vblank_on()` sends events at once: `drm_mode_config_reset()`
calls `drm_crtc_vblank_reset()`, which holds a reference with vblank disabled, so `drm_crtc_vblank_get()` fails and
`p3s_crtc_atomic_flush()` sends the event (V, `drm_vblank.c`). `p3s_dpkms_vblank()` and the connector type are
already per pipe.

## `panel=0` against the old module: every possible difference (by reading)
1. `drm_vblank_init()` count is `mode_config.num_crtc` instead of `1`. There is one CRTC, so it is 1 (V).
2. Encoder and connector creation moved into a function. Order is still plane, CRTC, vblank init, encoder, connector,
   attach, reset, and every error still returns before reset (V). Object IDs and `DP-1` are the same (I).
3. Structure layout changed; `lock` and `retry` have new lockdep class names (only visible in lockdep messages).
4. New `/sys/module/p3s_dpkms/parameters/panel`.
5. `p3s_dpkms_hotplug()` uses `pipe->drm`, set before `ops->init()`; no backend calls it before that (V).
6. Module init has one added check, not taken with `panel=0`; two added includes generate no code here (V).
7. Log line: the added `%s` is empty. Driver struct, fops and GEM type are the old ones (V).

Retry delays and count, `vblank=0|1`, the vblank off switch, `vblank_ctrl` gating, `drm_gem_fb_create_with_dirty`,
damage copy, remove/shutdown order are unchanged. `p3s_dp` (stop order defaults) is untouched (V).

## `panel=1` differences to expect (merged8 build)
- Dumb buffers are contiguous CMA memory, mapped write-combined (V, `drm_gem_dma_helper.c`). The CPU copy then
  *reads* uncached memory, so it may be much slower than shmem (I). That is what the speed test measures.
- A dma-buf import that is not contiguous is refused with `-EINVAL` (V, same file). Buffers from Panfrost would be
  such (I): a compositor that renders on the GPU into its own buffers could fail where shmem accepted them.
- **Slice 8 risk: every dma-buf import is unusable for scanout, contiguous ones too.** An import has no kernel
  mapping (`dma_obj->vaddr` is NULL), `drm_gem_dma_vmap()` returns that NULL, and `drm_gem_vmap_locked()` turns it into
  `-ENOMEM`, so the commit fails in the shadow plane's `prepare_fb`; no NULL is copied from (V, source). The plan's
  "keeps working through the GEM vmap" holds for dumb buffers only. `DRM_GEM_DMA_DRIVER_OPS_VMAP` would map
  contiguous imports; the plan names the plain macro, so it was left.
- `drm_dma_helper` must be built in or loaded before `insmod` if merged8 makes it `=m` (A: it is `=y`).

## On-phone test (lead or owner; not run)
Preconditions (plan): watchdog armed, pstore working, `journalctl -k -f` over SSH, compositor stopped, battery above
50 %. This `p3s_dpkms.ko` has **no PM ops**: if the phone runs `p3s_dpkms-pm.ko`, do not suspend with this one, and
reinstall the PM one afterwards if wanted. Check `sha256sum -c SHA256SUMS`. Use the parameters the phone uses today to load `p3s_dp`.

### A. merged7a, `panel=0`
| Step | Expected | Stop if |
|---|---|---|
| `rmmod p3s_dpkms; insmod p3s_dpkms.ko backend=decon2` (`p3s_dp` may stay loaded: same file) | `decon2: 1920x1080 buffer at ... (dma_alloc_wc)`, `decon2 backend, 1920x1080 scanout` with no suffix (V strings) | probe error, hang |
| `cat /sys/module/p3s_dpkms/parameters/panel` | `N` | |
| `modetest -M p3s-dpkms -c` | one connector, `DP-1`, `connected` with the monitor | |
| `modetest -M p3s-dpkms -s <dp>:1920x1080-60 -v` | picture, `decon2: vblank from irq N`, `freq:` about 60 Hz (I) | no picture, timeouts, `flip_done` errors, storm message |
| `top` while that runs | record `freq:` and CPU: the `panel=0` baseline for C | |
| unplug, wait 15 s, replug, repeat | `disconnected`, then `connected` and picture | no recovery |
| `rmmod p3s_dpkms`, then insmod again | clean, no oops or leak message | oops, "buffer ... is leaked" |
| one run with `vblank=0` | picture, no irq line, flips do not stall | stall |

Any DP regression here is the slice's stop condition: go back to merged7a's `p3s_dpkms.ko` (`9c8d2e5c...`).

### B. merged7a, `panel=1`
`insmod p3s_dpkms.ko panel=1 backend=decon2` fails ("Operation not supported"), dmesg has
`p3s-dpkms: panel=1 needs a kernel with CONFIG_DRM_GEM_DMA_HELPER, ...`, no new card (V by reading). A following
`panel=0` load works.

### C. merged8, after rebuilding both modules against it
| Step | Expected | Stop or record |
|---|---|---|
| repeat A with `panel=0` | same as A | regression: stop |
| `insmod p3s_dpkms.ko panel=1 backend=decon2` | log line ends `, DMA GEM` | load error, CMA allocation failure |
| `grep Cma /proc/meminfo` before and during `modetest` | `CmaTotal: 196608 kB`; `CmaFree` drops while buffers exist | |
| `modetest ... -v` with `top` | picture from GEM DMA; record `freq:` and CPU | under 50 flips/s or one core busy: note it, schedule slice 9 before slice 8, continue with slice 6 |

## Follow-ups
- Scratch copies on <build-host> under `s21Ultra/build/ext-panel-s5/`: `gemdma-check/`, `pm-check/`. Never ship from them.
- Rebuild against merged8 (`src/wt-merged8` and `build/v103-merged8a-hs` exist on <build-host>, without a `.config` or
  `Module.symvers` when checked). <build-host> `dp-merged8/` holds the **pre-slice-5** `drv.c`; use `dp-panel-s5/` or
  recopy `dp/`.
- `patches/suspend/p3s_dpkms-pm.diff` (and merged7's copy) still **applies with offsets but no longer compiles**:
  `'struct p3s_dpkms' has no member named 'retry'` (V). In `p3s_suspend()` it must be `&p->dp.retry`. Not edited here.
