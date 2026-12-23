# 32. `p3s_dpkms`: KMS driver skeleton (generic part of slice 4 of artifact 27)

Built on <build-host>, **not loaded or run anywhere**. Everything under "Expected" is a prediction from the source.

## Build

`make -C ~/s21Ultra/src/wt-extdisp O=~/s21Ultra/build/v103-extdisp-wd-hs ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=$PWD W=1 modules`: exit 0, 0 warnings (`dp/p3s_dpkms/build.log`). No DRM option is missing: KMS helper, GEM SHMEM, client setup and fbdev emulation are built in, so the module has no `depends`.

`dp/p3s_dpkms/wd/p3s_dpkms.ko`, vermagic `7.3.0-p3s-rescue+` (same as `dp/p3s_dp/wd/p3s_dp.ko`), sha256
`39854f0f3cd32b50d0d90f1867affc19723b5c49b0c6e026ebfdb3363a00cac3`.

## Structure (`dp/p3s_dpkms/`)

| File | Content |
|---|---|
| `drv.c` | platform driver and self-registered device, plane, CRTC, encoder, DP connector |
| `p3s_dpkms.h` | `struct p3s_scanout`, `struct p3s_backend_ops` (hooks documented there), `p3s_dpkms_hotplug()` |
| `backend_dummy.c` | 1920x1080 vmalloc buffer, logs every hook |
| `backend_decon2.c` | stub; `init()` returns `-EOPNOTSUPP`, TODOs name the design sections |
| `edid.c` | `dp/results/monitor.edid` as an array (checked byte-identical) |

Module parameters: `backend=dummy|decon2`, `fbdev=0|1` (default 0; with 1 the console may enable the display), `connected=0|1` (dummy, writable, seen within about 10 s).

Additions to the requested hooks: `init`, `fini`, and an optional `mode_valid` (decon2 needs it to limit the pixel clock).

Behaviour:
- No `drm_vblank_init` (reason in the `drv.c` header comment). Flips are not throttled and can tear.
- Only modes matching the scanout size are offered. The dummy also rejects clocks above 148500 kHz, because the EDID's first (preferred) timing is 1080p120 at 296.36 MHz.
- A commit copies the frame and calls `flush()` **before** `enable()`.
- `enable()` cannot fail the commit (atomic enable is void); the error is only logged.

## APIs and their models in `src/wt-extdisp`

| Used | Model |
|---|---|
| `devm_drm_dev_alloc`, `drm_dev_register`, `drm_client_setup`, `drm_dev_unplug` + `drm_atomic_helper_shutdown` | `drivers/gpu/drm/tiny/gm12u320.c` |
| `drm_edid_alloc`, `drm_edid_connector_update`, `drm_edid_connector_add_modes`, `drm_edid_free` | same, `gm12u320_conn_get_modes` |
| `DRM_GEM_SHADOW_PLANE_FUNCS` / `_HELPER_FUNCS`, `DRM_GEM_SHMEM_DRIVER_OPS`, `DRM_FBDEV_SHMEM_DRIVER_OPS` | `include/drm/drm_gem_atomic_helper.h`, `drm_gem_shmem_helper.h` |
| damage iteration, `drm_gem_fb_begin_cpu_access`, `drm_fb_memcpy`, `drm_fb_clip_offset` | `drivers/gpu/drm/sysfb/drm_sysfb_modeset.c`, `drm_sysfb_plane_helper_atomic_update` |
| `struct drm_atomic_commit *` in helper callbacks | `include/drm/drm_modeset_helper_vtables.h` |
| no-vblank flip completion | `drm_atomic_helper.c`, `drm_atomic_helper_fake_vblank` |

This tree also has `include/drm/drm_vblank_helper.h` (core vblank timer, `DRM_CRTC_VBLANK_TIMER_FUNCS`). It is the candidate fix if unthrottled flips become a problem; not used here.

## On-phone test (dummy backend, no display hardware)

Stop niri or any other compositor first: it may pick up the new card and hold DRM master. `modetest` comes from libdrm's tests; check `command -v modetest`.

```sh
insmod p3s_dpkms.ko                 # backend=dummy
dmesg | tail
modetest -M p3s-dpkms -c            # note the connector id
modetest -M p3s-dpkms -p            # note the CRTC id
modetest -M p3s-dpkms -s <conn>@<crtc>:1920x1080-60          # Enter to quit
modetest -M p3s-dpkms -s <conn>@<crtc>:1920x1080-60 -v       # page flips, Enter to quit
echo 0 > /sys/module/p3s_dpkms/parameters/connected; sleep 11
modetest -M p3s-dpkms -c
echo 1 > /sys/module/p3s_dpkms/parameters/connected
rmmod p3s_dpkms
dmesg | tail -20
```

Expected:
- insmod: `Initialized p3s-dpkms 0.1.0`, `dummy backend, 1920x1080 scanout`, a new `/dev/dri/card*` and no new `renderD*`.
- `-c`: one `DP-n` connector, `connected`, size 344x195 mm, only 1920x1080 modes, none above 148500 kHz (60 Hz, probably also 59.94). dmesg has `dummy: detect: connected` and `dummy: get_edid`.
- `-s`: the command returns after Enter. dmesg shows `dummy: flush 1 1920x1080+0+0`, then `dummy: enable ... 148500 ...`, then `enable: line 0` with approximately `c0c0c0 c0c000 00c0c0 00c000 c000c0 c00000 0000c0` (the SMPTE bars; this proves the copy, pitch and colour order). On exit, `disable after N flushes` may appear.
- `-v`: flips complete with no `commit wait timed out` or `flip_done timed out`. The printed rate will be far above 60 Hz.
- `connected=0`: the connector reads `disconnected`.
- `rmmod`: `disable ...` if the display was still on, then `dummy: fini after N flushes`; no WARN.

Also worth running: `insmod p3s_dpkms.ko backend=decon2` must fail with "No such device" and log `decon2 backend is not implemented yet`; `insmod p3s_dpkms.ko fbdev=1` then `rmmod` exercises unload with the display enabled, but only if `dummy: enable` is in dmesg before the `rmmod` (the console may not be applied while simpledrm's fb0 is in use).

## What `decon2` must implement

| Hook | Work | Design section |
|---|---|---|
| `init` / `fini` | map the no-map reservation (WC), registers, clocks; never touch the SysMMUs | 2 B, 3 slice 3 |
| `scanout_map` | 1920x1080, pitch 7680, in the reservation | 3 slice 3 |
| `detect` | max77705 alt-mode/HPD state; call `p3s_dpkms_hotplug()` | 3 slice 5 |
| `get_edid` | both blocks over AUX, e.g. `drm_edid_read_custom()` | 3 slice 4 |
| `mode_valid` | 148.5 MHz 1080p60 only | 4 question 1 |
| `enable` | train, route, SST1 timing, DECON2, DPP2, window, start | 1, 3 slices 1b/1c |
| `disable` | stop DECON2, stop video, restore DPIF_SEL, bounded waits | 3 "restore" |
| `flush` | drain write-combine (`wmb()`) | 1 per-flip path |

The DP code still lives in `dp/p3s_dp`; moving or exporting it is not done.
