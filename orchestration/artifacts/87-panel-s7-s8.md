# 87. Panel KMS slices 7 and 8: DPMS, unload/reload, console, opt-in boot scripts

2026-12-23. **Built only. The phone was not contacted; nothing below has run.** Plan: `plans/panel-kms.md`, slices 7, 8.
Labels: **V** verified (source or build output), **I** inferred, **A** assumed.

## Outputs
`out/extmods-panel-s7/` (V):

| File | sha256 |
|---|---|
| `p3s_dp.ko` | `fc481e2162b8e7523878d940b2ee5a690f83412080292a909cdeb62d943d7d5c` (identical to s6 and merged8a) |
| `p3s_dpkms.ko` | `b7eb5fb18237ad1bc762516350607193b161ed25b2c9286f425d4be6601eafb9` |

<build-host>, `src/wt-merged8` (`8dbe2c459`, clean), `O=build/v103-merged8a-hs`, `W=1`, 0 warnings. Vermagic
`7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, `this_module` `0x480`, no alias. checkpatch `--strict`: `drv.c`,
`panel.c`, `panel.h` 0/0/0; `backend_decon2.c` unchanged, its old 4 warnings and 1 check. `bash -n`/`sh -n` pass on the
three scripts; `shellcheck` is not installed.

Snapshot `dp/p3s_dpkms.before-slice7/`. Changed: `panel.c`, `panel.h`, `drv.c`. New: `staging/panel-kms/`.

## Where the task and the plan differ (task followed)
`staging/panel-kms/` (not `packaging/`); switch `/etc/p3s/panel-kms` (not `/etc/p3s-panel-kms`); merged8a (not merged6);
changed copies of the launch scripts (no new `p3s-panel-kms.service`, no README); `p3s_dp` parameters as the live script
has them (`sbu_sel=0 vid_late=1`, plus `params`), not the plan's `pn_inv=1`.

## Slice 7, per item
| Item | Done |
|---|---|
| Park while the panel is awake, in the CRTC hook | CRTC `atomic_disable`: wake if userspace blanked it, black splash, wait 100 ms for the latch, `drm_crtc_vblank_off` (event sent), `backlight_disable` |
| Keep the old buffer if the latch times out | As slice 6: held until a later latch |
| `atomic_enable`: wake, vblank on, then new base | In `panel_start()` (called from `atomic_begin`, where slice 6 starts the pipe): `backlight_enable` if blank, wait up to 200 ms for TE, IRQ, `vblank_on`; the flip follows |
| Missing backlight | Warning only; DPMS off then leaves a lit black panel. Looked up once at probe, `put_device` through devres |
| Plane hooks | No longer park when the CRTC is off (it would time out against a sleeping panel); new `parked` flag |
| Modeset that keeps the CRTC active | Parks, no sleep/wake |
| `exynos_dsim_bl.c` | Not changed |

Behaviour to know: DPMS on wakes the panel even if userspace had written `bl_power=4` before DPMS off. Brightness 0
keeps the panel asleep (that is the backlight driver), giving a `no TE after wake` warning.

**Brightness** is the existing `/sys/class/backlight/s6e3had-backlight`; Denial pairs it with a connected `DSI-1`
(`staging/brightness/TICKET-simpledrm-dsi.md`). No second backlight is registered.

### Unload and reload (rmmod)
- On rmmod the panel is put to sleep by the shutdown commit, woken again, and shows black with a **dim blue bar in the
  top 64 rows** (`0xff000060`): "driver gone, not dead".
- **Recovery without reboot: `insmod` the module again** (I). Slice 6 expected this to fail on the never-detached genpd
  devices. The new probe finds them on the display device's supplier links (`genpd:N:19f00000.display`, name format V in
  `pmdomain/core.c`) and reuses them; it then never detaches. With `fbdev=1` the console comes back. Needs the panel
  awake (brightness above 0). This walks `dev->links.suppliers` directly, without `device_links_read_lock` (not
  exported to my knowledge; only the probe of this device runs then): please review.
- **Not possible from this build: getting simpledrm back.** In principle a module could re-create the
  `simple-framebuffer` platform device (simpledrm is built in, V), but the node's populated flag, a second domain attach
  and the `DSI-1` numbering would all need checking (A). Not tried.
- Between rmmod and insmod there is no console and no DRM card for the panel. SSH is the way in.

### fbdev console
`panel=1 fbdev=1` is now allowed with `backend=decon2` (the `-EINVAL` is gone). The DECON2 connector is
`disconnected` without a sink (V), so with no monitor the console is 1440x3200 on the panel (I).
- Monitor present at load: console in the common size (top of the panel only, as seen today with the dummy), monitor lit
  by fbcon. It stays that size after an unplug until reload.
- Monitor plugged later: fbcon cannot fit 1920 wide into its 1440 wide buffer, so it stays on the panel (I).
- `backend=dummy` is a test backend and reports a monitor: add `connected=0` for a full-size console (V,
  `backend_dummy.c`).

`panel=0`: no code path changed (V by diff; not run).

## Register writes
**The module writes no new register.** Same list as artifact 83 (`INT_PEND` bit 12; DMA1 `+0x08/10/14/18/40`; `SHD_REQ`
bit 2). What changed is when the park set is written: in CRTC off (before the panel sleeps), at rmmod if not already
parked; no longer in the plane update/disable of an off CRTC. New read: `HW_TE_CNT` poll after a wake. New memory write:
the blue bar into the splash buffer.

**Indirect, new in effect:** DPMS now calls `exynos_dsim_bl`, which sends its DCS sequences (`off_mode=3` default: key,
`0x28`, `0x10`; on wake soft reset, DSC/PPS, `0x11`, `0x29`, DBV) and toggles the `TRIG_CON` mask around them
(`mask_decon` defaults to false, so the mask is not held while asleep) (V source).

## Slice 8, userspace (`staging/panel-kms/`)
| File | Change against the original |
|---|---|
| `p3s-niri-pre` (from `boot-niri`) | Guard block unchanged and first. With the switch file: load `/root/dp/panel-kms` with `panel=1 backend=decon2 fbdev=1` |
| `p3s-denial-run` (from `denial`) | If `p3s-dpkms` owns `DSI-1`: one session, `mobile` profile, card by driver name, Panfrost render, identity touch matrix, no `bl_power=4`, no mode file. Otherwise the old logic |
| `p3s-denial-dock` (from `denial`) | One-card mode: never restarts Denial, only runs `p3s-gadget-up` after an unplug |

Units are unchanged. Without the switch file the behaviour is the old one.

Fallback in `p3s-niri-pre`:
- checksum or insmod failure before the takeover (simpledrm still has `DSI-1`): old modules, same boot;
- failure after the takeover (no `DSI-1` left): **automatic reboot**; `panel-kms.trying` is still there, so the next boot
  renames the switch to `panel-kms.failed` and takes the old path;
- hang or reset within 120 s: the old guard gives one console boot (simpledrm), the boot after renames the switch.

Not covered: a module that loads but shows nothing, or Denial failing on the new card (then `OnFailure` starts niri).
Both need SSH: `rm /etc/p3s/panel-kms; reboot`.

## Install (opt-in; not done)
```
# laptop
scp out/extmods-panel-s7/{p3s_dp.ko,p3s_dpkms.ko,SHA256SUMS} <phone>:/root/dp/panel-kms/   # mkdir first
scp staging/panel-kms/p3s-{niri-pre,denial-run,denial-dock} <phone>:/root/panel-kms-scripts/
# phone
for f in p3s-niri-pre p3s-denial-run p3s-denial-dock; do
  cp -a /usr/local/bin/$f /usr/local/bin/$f.before-panel-kms
  install -m 755 /root/panel-kms-scripts/$f /usr/local/bin/$f; done
systemctl list-unit-files | grep -i p3s-dpms-bl-sync    # if present, disable it: it writes the backlight itself
# only after the ladder passes:
mkdir -p /etc/p3s && touch /etc/p3s/panel-kms && sync && reboot
```
First compare `/usr/local/bin/p3s-*` with `staging/boot-niri` and `staging/denial` (`diff`): the copies assume the phone
runs those versions.

## Rollback
`rm -f /etc/p3s/panel-kms; reboot` (old path, same scripts). Full: restore the `.before-panel-kms` files. No boot image,
module tree or unit changed.

## On-phone test ladder (lead or owner; SSH; not run)
Preconditions: watchdog armed, pstore working, `journalctl -k -f` open, switch file **absent**, Denial and niri stopped,
no other DRM user, battery above 50 %, panel awake, brightness above 0. `cd /root/dp/panel-kms; sha256sum -c SHA256SUMS`;
`rmmod p3s_dpkms p3s_dp`. `modetest` exits at once on closed stdin: always `sleep N | modetest ...`.
`BL=/sys/class/backlight/s6e3had-backlight`.

1. **Console.** No monitor. `insmod p3s_dp.ko sbu_sel=0 vid_late=1; insmod p3s_dpkms.ko panel=1 backend=decon2 fbdev=1`.
   Expect: console fills the whole panel; `modetest -M p3s-dpkms -c`: `DSI-1` connected, `DP-1` disconnected.
2. **DPMS** (through fbcon, no modetest needed): `echo 4 > /sys/class/graphics/fb0/blank; sleep 5;
   echo 0 > /sys/class/graphics/fb0/blank`. Expect in dmesg, in this order: `parking`, `splash latched`, `asleep`; then
   `awake`. Panel dark, back with console and the old brightness;
   `cat /sys/kernel/debug/exynos-dsim-backlight/dcs_state` sane.
3. **20 cycles** of the blank/unblank above, 3 s apart. No `not latched`, `no TE`, `flip_done`, DSIM timeout.
4. **Blank by backlight while flipping.** `sleep 20 | modetest -M p3s-dpkms -s <dsi>:1440x3200 -v`, during it
   `echo 4 > $BL/bl_power; sleep 5; echo 0 > $BL/bl_power`. Flips continue (slower, timer); warnings `not latched`
   are expected while asleep, `flip_done timed out` is not.
5. **Brightness** sweep: `for v in ...; do echo $v > $BL/brightness; sleep 1; done` up to `max_brightness`, not 0.
6. **Unload and reload.** `rmmod p3s_dpkms`: panel awake, black with a blue bar at the top. Then the same `insmod`:
   `reload, power domains still held`, `panel gate PASS`, console back, `DSI-1` (not `DSI-2`). Twice. If the insmod
   fails: note dmesg, reboot.
7. **Monitor.** Plug it: console stays on the panel. `sleep 10 | modetest -M p3s-dpkms -s <dsi>:1440x3200 -s <dp>:1920x1080-60 -v`.
   Then repeat one DPMS cycle with DP active.
8. **GBM:** `mesa-g78-env /root/gfx/gbmprobe /dev/dri/<card>` says Mali-G78 and allocates 1440x3200. Not llvmpipe.
9. **Switch on, no monitor**, reboot: Denial on the panel; after 2 minutes `/etc/p3s/panel-kms` still exists and
   `/var/lib/p3s/panel-kms.trying` does not. Screen off/on with the power button or idle timeout, brightness slider.
10. **Desk:** plug the monitor: `DP-1` desktop without a session restart, monitor touch, Denial's "Phone screen" off
    turns the panel off (`asleep`) and on. Unplug: phone shell back, USB SSH back. `grep Cma /proc/meminfo`. 30 minutes.
11. Reboot twice, once with the monitor attached.

Fallback check (once, before relying on it): back up `/root/dp/panel-kms/SHA256SUMS`, change one hex digit in it, reboot
with the switch on: the journal says `checksum failed` and the old path comes up. Restore the file.

## Stop conditions
A wake that needs a reboot (then keep "off" as `bl_power` only and report); `flip_done timed out`; interrupt storm; DCS
FIFO or DSIM errors; black panel after probe; GBM on llvmpipe; CMA allocation failures; two hangs in a slice; S2MPU/SysMMU
fault or DPU `DEADLOCK`; panel output that a reboot does not repair.

## Not done
- Nothing ran on the phone, no independent review.
- No PM ops: **do not suspend** with `panel=1` (check that Denial's power button does not suspend).
- simpledrm restore on unload (above). Slice 9.
- niri fallback on the one-card setup is untested. `p3s-outputs` still names `Unknown-1` (mismatch with `DSI-1`,
  pre-existing): with a monitor it may blank the panel and not turn it back on. Not edited.
- `p3s-dpms-bl-sync` not inspected (needs the phone). `outputs.conf` already lists `DSI-1`.
