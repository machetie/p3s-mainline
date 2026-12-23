# Plan: panel KMS in p3s_dpkms (DSI-1 + DP-1 on one card)

Design and register table: `orchestration/artifacts/52-panel-kms-design.md` (read it first). One slice per worker, about
60 tool calls. Slices run in order. Slice 9 is optional.

## Rules for every slice

- Workers build only. **Workers do not touch the phone**; the on-phone test is for the lead or owner.
- `dp/` is not under git and other workers edit it. Before changing it: re-read the files, `cp -a` the directory to
  `dp/<name>.before-panel-N`, and stop if files change under you.
- Build on <build-host> (`plans/build-host.md`), against merged6 (artifact 61; lead confirms what the phone runs): source
  `src/wt-merged6` (changes **uncommitted**), output `build/v103-merged6-hs`. Copy sources to a fresh directory on <build-host>
  (as `~/s21Ultra/dp-panelprobe/`), do not rsync over its `dp/`. `W=1`, zero warnings. Put `.ko`, log and `SHA256SUMS`
  in `out/extmods-panel-sN/` (slice 1: `out/extmods-panelprobe/`). All modules share one vermagic: check sha256 before insmod.
- Before any on-phone test: watchdog armed, pstore working, `journalctl -k -f` open over SSH, compositor stopped unless the
  test says otherwise, battery above 50 %.
- Never write `TRIG_CON`, `DECON_CON_WIN`, window geometry, DSC, DSIM or any DECON0 register not listed in the slice.
- Report to `orchestration/artifacts/` (next free number).

## Slice 1. Read-only panel probe (current boot, simpledrm bound): DONE 2026-12-23, `GATE PASS` on the phone

`dp/p3s_panel_probe/`, `.ko` in `out/extmods-panelprobe/`, details and phone test order in
`orchestration/artifacts/69-panel-probe.md`. One debugfs file per register in `/sys/kernel/debug/p3s_panel/` (this replaces
the `cmd`/`dump` command planned earlier), plus `te_rate` and `gate`. No register writes. Reads are refused unless
simpledrm is bound. DECON0 `+0x00` was dropped (not in the design's register table).
Phone, after the reads: `mesa-g78-env /root/gfx/gbmprobe /dev/dri/<p3s-dpkms card>` with `p3s_dpkms` loaded (artifact 22):
it must say Mali-G78 and allocate an XRGB8888 scanout BO. A failure does not block slices 2-7, but start a Mesa task then.
Stop: hang, or `GATE FAIL` (report; do not continue to slice 2).
Result (`dp/results/panel-probe-2026-12-23.txt`): all reads worked. `GLOBAL_CON` `0x113` (boot log `0x133`; bit 5 taken to be
idle status, gate now `(v & ~BIT(5)) == 0x113`), DMA1 format 0 (ARGB8888), `INT_EN` `0x3011` already set by the bootloader
(inferred), `INT_PEND` `0x3000`, TE 60 Hz (each 16-bit half +61 per second).

## Slice 2. Frame interrupt count: DONE 2026-12-23 on merged7a, PASS (312/311 vs te 311 in 5 s)
**BUILT 2026-12-23, not run** (`out/extmods-panel-s2/`, artifact 72).
`INT_EN` already reads `0x3011`: it is written only if bits are missing, and restored to the saved value.
Refused if TE does not advance. Expected afterwards: `int_en` `0x3011`, `int_pend` `0x3000`.

Files: `dp/p3s_panel_probe/p3s_panel_probe.c` only (snapshot the directory first). Output `out/extmods-panel-s2/`.
Add debugfs `irq` (0600): writing `1`..`10` runs for that many seconds (else `-EINVAL`), reading returns the last result.
- Refuse unless the gate passes (factor `gate_show`'s table into a function).
- Map SPI 250 (frame start) and 249 (frame done) as `decon2_vblank_init()` in `dp/p3s_dpkms/backend_decon2.c` does:
  `irq_create_of_mapping()` on the `arm,gic-v3` node, `IRQ_TYPE_LEVEL_HIGH`, `request_irq` with `IRQF_NO_AUTOEN`.
- Copy the storm cut-out from `decon2_irq()` in the same file.
- Save `INT_EN` (0x60); no pre-ack; write `saved|bit0|bit12|bit13` only if it differs; `enable_irq`. Handler: read `INT_PEND` (0x70), write back
  only bits 12/13, count them; on frame start read DMA1 `+0x440`. Return `IRQ_NONE` if neither bit is set.
- After the time: restore `INT_EN`, `disable_irq`, free both, report both counts, TE delta, last latched base, `INT_PEND`.
- Serialise runs with a mutex; `rmmod` must not leave an IRQ requested.

Checks: `W=1` and `checkpatch.pl --strict` clean; all writes go through `reg_write()` and only reach `INT_EN` and `INT_PEND` (list in artifact 72);
vermagic equals `p3s_dp.ko`; the phone is not touched.
Phone: `echo 5 > .../irq; cat .../irq`: about 300 of each (60 Hz), matching the TE delta; no storm; screen unchanged;
backlight writes work during and after; `int_en` reads its old value afterwards.
Stop: storm, hang, or zero interrupts (report `INT_PEND` polled values; do not guess other SPI numbers).

## Slice 3. One timed flip, simpledrm still bound: DONE 2026-12-23 on merged7a, PASS (owner saw bars, border, diagonal)
**BUILT 2026-12-23, not run** (`out/extmods-panel-s3/`, artifact 72). Latch = `SHD_REQ` bit 2 clear and `+0x440` equal.
Buffer: 4500 contiguous pages per flip, freed after the restore latched. Turn the backlight on first (`bl_power` 0).

Files: `dp/p3s_panel_probe/p3s_panel_probe.c` only. Output `out/extmods-panel-s3/`.
Add debugfs `flip` (0600): writing `1`..`10` (seconds).
- Refuse unless the gate passes, DMA1 `+0x08` format is 0 or 4, and no flip is pending.
- Device for DMA: `platform_device_register_simple("p3s-panel-probe", ...)`, `dma_coerce_mask_and_coherent(32)`;
  `dma_alloc_wc` of 18,432,000 B (from the 64 MiB CMA area), check DMA address == physical as `decon2_alloc_dma` does.
- Fill eight vertical colour bars (XRGB8888, pitch 5760), a white 8 px border and one diagonal line.
- Write only `DMA1+0x40 = addr`, then `DECON0+0x50 = BIT(2)`. Poll up to 100 ms for `SHD_REQ` bit 2 clear and `DMA1+0x440 == addr`.
- A delayed work restores `0xfa000000` the same way; `rmmod` restores too and frees only after `+0x440` reads
  `0xfa000000` (otherwise leak and say so).

Checks: build clean; report lists every register write (exactly: `DMA1+0x40`, `DECON0+0x50`); no `TRIG_CON` write.
Phone: `echo 5 > .../flip`. Pass: bars in the order written (red bar is red), border on all four edges, straight diagonal
(no wrap or skew), console returns after 5 s, `dmesg` shows both latches, backlight still works. Repeat 10 times.
Stop: wrapped/skewed/black image, latch timeout, DMA error, hang. A wrap means the design's flip method is wrong: do not
start slice 4; report the DMA1 registers in both states.

## Ticket K1 (kernel side, before slice 4). CMA 64 MiB to 192 MiB

Today: `linux,cma`, 64 MiB, ends up at `0xac000000` (DTS `exynos2100-p3s.dts` lines 270-278 in `wt-merged6`).
Change only `size = <0x4000000>` to `size = <0xc000000>`; keep `alignment` 4 MiB and
`alloc-ranges = <0x00 0xa0000000 0x10000000>`. Update the DTS comment if it names a size.
- `0xac000000 + 192 MiB` is **not** used: it ends at `0xb8000000`, past the `alloc-ranges` end `0xb0000000`. (It is inside
  the DRAM range and clear of DT carveouts, but the window would have to move; no reason to.)
- Expected block: top-down, `0xa4000000-0xafffffff`. Verified: `0x998b0000-0xb89fffff` is one memory range with no static
  carveout (`dp/results/crash2.dmesg` line 50; artifact 36 "CMA placement"). Not verified: bootloader/dtbo additions,
  initrd placement, and DPU/UFS access (S2MPU) below `0xac000000`.
- If the allocation fails the kernel falls back to a 64 MiB block at an automatic, unproven place: that is a failure.
- `CONFIG_CMA_SIZE_MBYTES` stays 64 (unused while the node works).
Checks: decompiled DTB shows `size = <0xc000000>`; on the phone before flashing `grep -i -B3 -A3 'a[4-9a-b][0-9a-f]\{6\}'
/proc/iomem`; after: `created CMA memory pool at 0x...a4000000, size 192 MiB`, `CmaTotal: 196608 kB`, no
`s2mpu`/UFS errors, USB gadget and storage work.
Stop: other address outside `0xa.......`, smaller pool, any UFS/USB/S2MPU error: restore the old boot image.
May share slice 4's image; a separate flash first isolates a fault better.

## Slice 4. Boot image with node, CMA and helper (no behaviour change)

In a new branch/worktree of the running kernel source (e.g. `src/wt-panel`, branch `panel-kms`). Base it on **merged6**,
whose changes are uncommitted in `wt-merged6` (artifact 61): commit or apply that diff first. Branching from `typec-water`
alone loses the `DSI-1` connector name and the charger clamp. Keep `samsung,dsi-panel` and `samsung,decon-trig` on the
framebuffer node and `PL330_DMA` in the build script. Ticket K1 is included.
- `arch/arm64/boot/dts/exynos/exynos2100-p3s.dts`: add under the SoC bus node used by
  `exynos2100.dtsi` (check the label/path) a node `display@19f00000`, `compatible = "samsung,exynos2100-p3s-display"`,
  `reg` main `0x19f00000 0x1000`, win `0x19f10000 0x10000`, wincon `0x19f30000 0x10000`, dma `0x19cb1000 0x1000`
  (`reg-names` accordingly), `interrupts` SPI 250 and 249 level high (`frame-start`, `frame-done`), the six `clocks` of the
  `framebuffer` node with `clock-names`, `power-domains = <&pd_dpub>, <&pd_dpuf0>, <&pd_dpuf1>` with
  `power-domain-names`. Leave `simple-framebuffer` and the backlight node unchanged.
- Kconfig: `config P3S_KMS_HELPERS` bool "p3s display module helpers", `depends on DRM`, `select DRM_GEM_DMA_HELPER`; set
  `=y` in the build script.
- Build the image as merged6 was built (artifact 61), new name in `out/`, rebuild **all** out-of-tree modules.

Build check: `.config` has `CONFIG_DRM_GEM_DMA_HELPER=y`; decompiled DTB shows the node and CMA size; `Module.symvers` has
`drm_gem_dma_create` and `drm_fbdev_dma_driver_fbdev_probe` (or the current fbdev DMA symbol).
Phone (owner flashes, rollback image ready): boots; `Reserved memory: created CMA memory pool at 0xa.......` and
`CmaTotal: 196608 kB`; no new s2mpu/UFS errors; panel and DP work as before; repeat slice 3's `echo 5 > .../flip` (buffer now lower).
Stop: CMA not placed, UFS/USB errors, any regression.

## Slice 5. Two-pipe refactor, GEM DMA behind `panel=1` (no panel yet)

In `dp/p3s_dpkms/`: group plane/CRTC/encoder/connector per pipe so a second pipe can be added; keep DP logic as is:
backend-start retry, vblank from the DECON2 interrupt (artifact 51), its `vblank=0|1` parameter and off switch (56), and
interrupt gating through the `vblank_ctrl` backend op (60). `drm_vblank_init(drm, 1)` is now conditional (`drv.c:520`);
with two pipes it becomes 2 if either pipe has vblank, and a pipe without it must still send events at once. Do not change
`p3s_dp`'s stop order defaults (`vid_late=1 stop_mode=1`, artifacts 54/56). Add `bool panel` (default 0, 0444). With `panel=1` use a second `struct drm_driver` with
`DRM_GEM_DMA_DRIVER_OPS` and `DRM_FBDEV_DMA_DRIVER_OPS`, `drm_gem_fb_create_with_dirty` unchanged; shadow-plane helpers
keep working through the GEM vmap. In this slice `panel=1` only switches the GEM type.

Build check: clean, `checkpatch.pl --strict` no new findings.
Phone: `panel=0 backend=decon2` behaves as before (DP picture, replug). Then `panel=1 backend=decon2`: DP picture from
GEM DMA; `modetest -M p3s-dpkms -s <dp>:1920x1080-60 -v` flip rate and `top` CPU while animating. Record both.
Stop: DP regression with `panel=0`. If `panel=1` copy is too slow (under 50 flips/s or one core busy), note it and
schedule slice 9 before slice 8; continue with slice 6.

## Slice 6. Panel pipe and takeover

New `dp/p3s_dpkms/panel.c` (+ Kbuild). With `panel=1` register a `platform_driver` for
`samsung,exynos2100-p3s-display` instead of creating the fake platform device. Probe order, any failure before step 4
returns with simpledrm untouched.
**Connector name (stale since merged6):** simpledrm itself now reports `DSI-1`, and connector type IDs are a global per-type
counter (`drm_connector.c`, `drm_connector_enum_list[].ida`, verified in source). A DSI connector created while simpledrm
still holds its own would be named `DSI-2`. So remove the aperture **before** initialising the panel connector (step 4), and
confirm on the phone that the old ID was freed (inferred: freed synchronously when no fd is open).
**Proposal for the lead, not a settled change:** this moves the one-way step earlier than the design. Pipe setup failures
now happen after simpledrm is gone, and `panel_dry` no longer exercises pipe setup.

Probe steps:
1. Attach **and hold on** all three domains, then `devm_clk_bulk_get_all_enabled`, 32-bit DMA mask. Attaching alone is not
   holding: copy `simpledrm_device_attach_genpd()` in `drivers/gpu/drm/sysfb/simpledrm.c` (`dev_pm_domain_attach_by_id` plus
   `device_link_add` with `DL_FLAG_STATELESS | DL_FLAG_PM_RUNTIME | DL_FLAG_RPM_ACTIVE`).
2. Map registers; run the slice 1 gate.
3. Request IRQ 250 (disabled), storm cut-out.
4. `aperture_remove_conflicting_devices(0xfa000000, 1440*3200*4, "p3s-dpkms")`. From here on a failure means a dead console:
   allocate everything that can fail (GEM test allocation, modes, the DP pipe's backend) before this step.
5. Set up both pipes, `drm_vblank_init(drm, 2)`, `drm_dev_register`, fbdev client.

Panel pipe: primary plane XRGB8888 linear, full screen only, no scaling; CRTC accepts only 1440x3200; connector
`DRM_MODE_CONNECTOR_DSI`, one preferred mode 1440x3200@60 (use slice 1's measured rate), 71x158 mm, always connected.
Flip (GP `gs101_dpp_update`, but window bit only): write format, `SRC_SIZE`, `SRC_OFFSET`, `IMG_SIZE`, `BASEADDR_Y8`,
then `SHD_REG_UP_REQ = BIT(2)`; accept a pitch of at least 5760 that is a multiple of 4. Frame start IRQ:
`drm_crtc_handle_vblank`; send the driver-held flip event only when `DMA1+0x440` equals the new base. Commit tail:
`drm_atomic_helper_wait_for_flip_done`. Liveness timer as `decon2_watchdog`, which also completes a pending flip after
100 ms. Plane disable and `remove`: clear the splash (`memremap` WC), point DMA1 at `0xfa000000`, wait for the latch.
No `TRIG_CON` writes.

Add `bool panel_dry` (0444): probe stops after step 3 with everything held and DRM unregistered. Leave `fbdev` at its
default with `backend=dummy`, and do not enable it with `backend=decon2` (the client would also light DP).

Build check: clean; `modinfo` shows `panel` and `panel_dry`; report lists all register writes and the error unwind.
Phone, first: `panel=1 panel_dry=1`. In `pm_genpd_summary` and `clk_summary` the new device must hold `pd_dpub`, `pd_dpuf0`,
`pd_dpuf1` on and the six clocks enabled, beside simpledrm's own hold. `rmmod`. Do not go on unless this holds.
The fbdev console needs `fbdev=1` with `backend=dummy` for the console check below.
Phone, then: compositor and display manager stopped; `insmod p3s_dp.ko ...; insmod p3s_dpkms.ko panel=1 fbdev=1 backend=dummy`.
Expect console on the panel, `modetest -M p3s-dpkms -c` shows `DSI-1` (a `DSI-1` without `-M` may be simpledrm); `modetest -s <dsi>:1440x3200` pattern; `-v` about 60 flips/s, no
timeouts, no tearing; 10 minutes idle and a brightness sweep without DCS errors; `rmmod` leaves a black panel and no hang
(reboot to get the console back). Then (after a reboot) `backend=decon2`, `fbdev` off: both connectors, both patterns at once.
Stop: black panel after probe, `flip_done timed out`, interrupt storm, DCS `FIFO` errors.

## Slice 7. DPMS, backlight, robustness

Order matters: the latch is TE-gated and TE stops when the panel sleeps, so park **while the panel is still awake**.
The helper commit tail runs the CRTC disable before the plane disable, so the park goes in the CRTC hook.
`atomic_disable`: (1) point DMA1 at the black splash and request `BIT(2)`, (2) wait until `+0x440` reads `0xfa000000`
(100 ms; on timeout log it, and keep a reference on the old framebuffer until a later latch or forever), (3)
`drm_crtc_vblank_off` (sends any pending event), (4) `backlight_disable()` on
`backlight_device_get_by_name("s6e3had-backlight")`. If userspace already slept the panel through `bl_power`, wake it
(`backlight_enable`) before step 1. `atomic_enable`: `backlight_enable()`, then `drm_crtc_vblank_on`; program the new
base only once the panel is awake, or re-request the latch after the wake. Missing backlight device is a warning, not a failure. Drop the reference
with `put_device` on remove. Do not change `exynos_dsim_bl.c` unless a test shows a fault.

Build check: clean.
Phone: after each off, `dmesg` shows the splash latch before the panel command. 20 off/on cycles (`modetest -w <dsi>:DPMS:3` / `0`, or a compositor's output power): panel dark and back with the
right picture and brightness, `dcs_state` sane, no timeouts. Blank with `bl_power=4` while a `-v` flip loop runs: flips
continue (timer), no `flip_done` error. Test also with `backend=decon2` active.
Stop: a wake that needs a reboot; then keep `off` as `bl_power` only and report.

## Slice 8. Denial on one card, then autoload

Userspace. Read `orchestration/artifacts/45-desktop-shell.md` (lines 50-155) and `29-desktop-staging.md`, and the files in
`staging/denial/` (`denial-p3s.service`, `p3s-denial-run`, `p3s-denial-dock`, `p3s-denial-dock.service`,
`outputs.conf`) and `staging/desktop/` (`niri-p3s.service`, `99-p3s-monitor-touch.rules`). Also check for
`p3s-dpms-bl-sync` on the running rootfs. Create under `packaging/panel-kms/` (do not install):
`p3s-panel-kms.service` (loads `p3s_dp` with `sbu_sel=0 pn_inv=1`, then `p3s_dpkms panel=1 backend=decon2`, before the
display manager, `ConditionPathExists=/etc/p3s-panel-kms`, so removing one file restores simpledrm),
`p3s-denial-run` (copy of the current one changed to one session on the `p3s-dpkms` card with Panfrost as render device,
card found by driver name), and `README.md` listing which old pieces to disable (`p3s-denial-dock` and its service,
`p3s-dpms-bl-sync` if it fights the driver).

Build check: `systemd-analyze verify` on the unit; `bash -n` on scripts.
Phone: `gbmprobe` on the card reports Mali-G78 and a 1440x3200 BO (pick the card by driver name, not by `DSI-1`); Denial starts with `DSI-1` mobile, plug the monitor:
`DP-1` desktop, windows move; brightness slider works; `grep Cma /proc/meminfo` under load; 30 minutes use. Then enable the
unit and reboot twice; reboot once with the monitor attached.
Stop: GBM falls back to llvmpipe (report the Mesa loader output; do not rename the driver blindly), CMA allocation
failures, boot without any picture (remove the flag over SSH).

## Slice 9 (optional). Zero-copy DP flips

In `p3s_dp.c` add a debugfs choice for `decon flip`: (a) today's, `+0x440/0x444/0x410` then `BIT(window)` (what t2s does on
DP, artifact 27 line 33); (b) current registers `+0x40/0x44/0x10` then `BIT(window)` only (t2s found this route to stall
with the all-window latch, same line). A/B them on the phone first; neither is known good here, `decon flip` wrapped with
(a). Then add `p3s_dp_scanout_flip(u32 base)` with the winner; plane update in `p3s_dpkms` uses it and completes
on DECON2 frame start after the latch check. Keep the copy path behind a parameter.
Phone: first the A/B, then the winner alternating two patterns 100 times, then `modetest -v`.
Stop: any wrap or shift: revert to copy and report.

## Global stop conditions

Phone hangs twice in one slice; any loss of panel output that a reboot does not repair (restore the previous boot image);
S2MPU/SysMMU fault or DPU `DEADLOCK` in dmesg.
