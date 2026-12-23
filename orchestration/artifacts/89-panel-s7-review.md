# 89. Review of panel KMS slice 7 (DPMS, unload/reload, fbdev with decon2)

Read-only source review of `dp/p3s_dpkms/` against `dp/p3s_dpkms.before-slice7/`, checked against `src/wt-merged8`.
Nothing was run on the phone. **V** = verified in source, **I** = inferred.

**Result: 0 blockers, 0 majors, 4 minors.** The insmod, blank/unblank, flip + `bl_power`, rmmod, insmod sequence looks
safe to try with brightness above 0 throughout.

## Findings

### 1. minor: partial domain reuse falls through to a path that detaches the reused domains
`panel.c:127-175`
- Sequence: `panel_domains_reuse()` finds 1 or 2 of the 3 `genpd:N:` links, leaves `pd_dev[]`/`pd_link[]` filled and
  returns false. The release action is registered with `taken == false`. `dev_pm_domain_attach_by_id()` then fails on
  the duplicate device name, and `panel_domains_release()` runs `device_link_del` + detach on the later, reused
  indices, with DECON0 still scanning.
- Reachability (I): not reachable from this driver, which attaches all 3 or releases all before the takeover, and the
  node has 3 domains (V). Defensive only.
- Fix: if `found > 0 && found < P3S_PANEL_DOMAINS`, set `p->taken = true` and return `-EBUSY`.

### 2. minor: with a monitor present at load the console buffer is 1920x3200 (about 24.6 MB), which nothing pre-checks
`drv.c:849-850`, `panel.c:437-460` (`panel_test_alloc` allocates only the 18.4 MB panel size)
- V: `__drm_fb_helper_find_sizes()` takes the buffer as max width x max height over both CRTCs (1920x3200) and the
  visible size as the minimum (1440x1080).
- Failing sequence (I): CMA cannot give 24.6 MB contiguous. fbdev setup fails after simpledrm is gone, insmod still
  succeeds, so there is no console and an insmod-failure fallback does not trigger.
- Not in the test ladder's step 1 (no monitor there). Fix: with `fbdev` and a DP backend, test-allocate
  `dp.so.width * P3S_PANEL_HEIGHT * 4` before the takeover. Or just check step 9/10 with a monitor at load.
- The report's "common size" refers to the visible area only.

### 3. minor: rmmod at brightness 0 leaves the old buffer latched, and the reload error message points the wrong way
`panel.c:971-983`, `panel.c:240-243`
- Sequence: brightness 0, `rmmod`. The wake stays asleep (backlight driver, V), the splash is not latched, no blue bar,
  no "unloaded" line. The held GEM reference is leaked on purpose, so the DMA still reads valid memory (V).
  The next `insmod` fails the gate (`-EAGAIN` or latched base mismatch) and says "bl_power 0", but `bl_power` is
  already 0; brightness is what is needed.
- No hang (I). Recovery: raise brightness, insmod again.
- Fix: mention brightness in the gate message.

### 4. minor: a modeset that keeps the panel CRTC active while blanked through sysfs wakes the panel
`panel.c:816-833`, `panel.c:597-602`
- Sequence: `bl_power=4`, then a commit with `mode_changed`/`connectors_changed` and `active` still true.
  `atomic_disable` parks against a sleeping panel (100 ms, "splash not latched"), stops, and `panel_start()` then calls
  `panel_wake()`, overriding `bl_power=4`.
- Hardly reachable: one mode, one connector. No hang. Not in the test sequence. No change needed now.

## Questions answered

### 1. Unload/reload: OK
- V: `dev->links.suppliers` is the list hooked through `c_node`; the genpd device name is `genpd:%u:<dev>`
  (`pmdomain/core.c:3505`).
- V: stateless links are not touched by `device_links_driver_cleanup()` or unbind, so links and virtual devices
  survive rmmod. No reference is taken or dropped on reuse, and none is needed.
- V: `device_link_del()` removes from the lists synchronously (`__device_link_del`), so a released first load
  (`panel_dry`, failure before takeover) leaves no stale entry to reuse.
- V: the supplier usage count from `DL_FLAG_RPM_ACTIVE` stays. Unbind releases it only via `pm_runtime_reinit()` on an
  `RPM_ACTIVE` consumer, and nothing here makes the display device active (I). `get/put_suppliers` around the second
  probe is balanced.
- V: `device_links_read_lock` has no `EXPORT_SYMBOL` in `core.c`. Walking without it is acceptable here (I): the device
  lock is held and nothing else deletes these stateless links.
- V: devres on the second remove has no domain action; IRQ is freed before the DRM device. The extra
  `clk_bulk_prepare_enable` per load only raises the enable count.

### 2. DPMS ordering: OK
- Flip events (V): armed in `atomic_flush` only while running, sent by the IRQ, by the watchdog after 100 ms, or by
  `panel_stop()` before `drm_crtc_vblank_off()`. With the CRTC off they are sent at once. No path found that loses one.
- Vblank references are balanced (V): one get per armed event, one put in `panel_event_send()`.
- Registers (V): domains and clocks stay on after takeover; plane update and disable write nothing while the CRTC is off.
- No sleep in atomic context (V): wake/sleep run from the commit tail hooks and remove.
- Commit while blanked by `bl_power=4` (V): `panel_start()` returns early, the flip writes the DMA registers, the latch
  waits for TE, the watchdog completes the event after about 100-150 ms. Held buffers stay within 3 of 4 slots. DPMS
  off then wakes, parks and sleeps again.
- `fb0/blank` produces a second `fb_blank(1)` from fbcon and backlight notifications (`use_count`); traced, both are
  harmless with `exynos_dsim_bl`.

### 3. IRQ and locking: OK
- V: `panel_stop()` deletes the self-rearming watchdog synchronously and `disable_irq()` waits for the handler; remove
  always goes through it; devm frees the IRQ before the DRM device memory.
- The unlocked `stormed` check can at most leave the disable depth at 2 on a line that is never re-enabled.

### 4. fbdev + decon2 + panel: OK apart from finding 2
- V: the panel plane accepts the larger shared buffer (pitch 7680, src 1440x3200).
- V: rmmod with fbcon bound: `drm_dev_unplug()` unregisters fbdev, the fb removal turns the CRTCs off
  (`atomic_disable` is deliberately not under `drm_dev_enter`), then remove wakes and re-checks the park. A buffer that
  did not leave the DMA stays referenced. An open `/dev/fb0` from userspace pins the module.

### 5. Test sequence
Nothing found that hangs or oopses. Expect one extra sleep/wake cycle during rmmod (turned off, then woken for the bar).

## Also checked
- `out/extmods-panel-s7/*.ko` hashes match the report.

## Not checked
- No build or checkpatch re-run.
- `backend_decon2.c` internals and `p3s_dp` on reload (unchanged in this slice; skimmed init/fini only).
- DCS timing and behaviour of `exynos_dsim_bl` on real hardware, including whether the panel latches after wake.
- Reboot now puts the panel to sleep through the shutdown commit; that the bootloader brings it back is assumed (I).
- Slice 8 scripts.
