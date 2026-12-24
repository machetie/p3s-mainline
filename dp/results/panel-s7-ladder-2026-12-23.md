# Panel KMS slice 7: phone test ladder, 2026-12-23 (phone clock 05:11 to 05:40)

Kernel merged8a (`7.3.0-p3s-rescue+`). Modules `out/extmods-panel-s7/` (`p3s_dpkms.ko` `b7eb5fb1...`, `p3s_dp.ko`
`fc481e21...`), on the phone in `/root/dp/panel-kms/`, checksums verified there. No monitor attached. Phone on battery
(53 % at the start, 48 % at the end), Wi-Fi SSH only. Raw phone log: `panel-s7-ladder-phone-log-2026-12-23.txt`;
kernel log stream: `slice7-kmsg-2026-12-23.log`; trigger register log: `panel-trig-watch-2026-12-23.txt`.

"Instrument" below means: kernel messages, interrupt counters and register reads. **Nobody looked at the screen for
these steps**; the owner's eyes are still needed for picture, touch and the brightness slider.

## Results (ladder of artifact 87)

| Step | Result | Evidence (instrument) |
|---|---|---|
| 1 Console on the panel | PASS after one repair, see "Trigger" | `DSI-1` connected, `DP-1` disconnected, `fb0` = `p3s-dpkmsdrmfb` 1440x3200, frame interrupt 60/s |
| 2 Screen off/on through fbcon | PASS | `parking`, `splash latched`, `asleep`, then `awake`, in that order; 0 frame interrupts while off, 60/s after; brightness back at 800 |
| 3 20 off/on cycles, 3 s apart | PASS | 20 of each message; 0 `not latched`, `no TE`, `flip_done`, timeouts or errors; frame rate back after every wake |
| 4 Flips while the backlight is switched off and on | PASS | modetest 60 Hz, 22 and 15 Hz during the 5 s off (timer fallback, expected), 60 Hz again; 12 `not latched` while off (expected), 0 `flip_done` |
| 5 Brightness sweep 1 to 2047 | PASS (readback) | `actual_brightness` follows every value; 1 is clamped to 8 |
| 6 Unload and reload, twice | PASS | `unloaded, blue bar at the top`; `reload, power domains still held`; `panel gate PASS`; console back; connector is `DSI-1` again; trigger register unchanged |
| 7 Monitor | not run | needs the monitor |
| 8 GBM on the new card | PASS | `Mali-G78 MC14 (Panfrost)`, 1440x3200 scanout buffer, `PASS` |
| 9 Denial on the new driver, by hand | PASS | `p3s-denial: one card`; hardware GLES; buffers imported for direct scanout; 60 frames/s; GPU idle when the shell is idle |
| 9 Boot switch on, reboot | PASS | boot 14.5 s; Denial active on `card2`; after 2 minutes `/etc/p3s/panel-kms` is there and both `.trying` markers are gone |
| 10, 11 Desk, reboots with monitor | not run | need the monitor |

Independent code review of the slice (artifact 89): 0 blockers, 0 majors, 4 minors; reload path approved.

## Finding 1: the old driver could not be unloaded (the cause of "module in use")

A Denial session that exits leaves its last framebuffer on the plane (it closes the framebuffer without disabling the
output). The framebuffer keeps a handle on its buffer, the buffer keeps its exported dma-buf, and the dma-buf holds a
reference on the driver module: `refcnt 1`, no process, no DRM client. The launcher's stopgap (`ACTIVE:0`) stops the
scanout but does not detach the framebuffer.

Release, verified (refcnt 1 -> 0, dma-buf objects 1 -> 0):

    modetest -M p3s-dpkms -a -w <plane>:FB_ID:0 -w <plane>:CRTC_ID:0 -w <crtc>:MODE_ID:0 -w <crtc>:ACTIVE:0 -w <conn>:CRTC_ID:0

The same pin will appear after any Denial session on the new driver; a later `rmmod` needs this commit first.

## Finding 2: the panel's frame trigger is switched off behind the driver's back

DECON0 `TRIG_CON` (`0x19f00030`) is `0x3061` when frames flow (hardware trigger on) and `0x3070` when they do not
(trigger off and masked, the state the bootloader leaves). With `0x3070` the panel keeps its last picture and every
flip logs `not latched after 100 ms`.

Seen going back to `0x3070` four times on 2026-12-23, each time repaired only because the backlight driver happened to
run next (it rewrites the bit and logs `DECON0 HW_TRIG_EN cleared ... restoring BIT(0)`):

| When (kernel time) | What ran just before |
|---|---|
| boot, between 0.37 s and 10.37 s | simpledrm had set `0x3061` at 0.367 s; then `clk: Disabling unused clocks` (0.694 s), `genpd: Disabling unused power domains` (0.699 s), initramfs, systemd start |
| 264.5 s | old driver: DECON2 stopped after a monitor unplug (`restore: 120 register writes undone`) |
| 376.9 s | the same, second unplug |
| between 377 s and 1223 s | old `p3s_dpkms` unloaded at 1195.1 s (it gives up its hold on the display power domains), or the link teardown at 379 s |

Not the cause (checked): panel sleep and wake (20 cycles, register read after each), unload and reload of the new
driver (it never lets go of the power domains), the GPU power domain going off. No kernel code other than simpledrm
and the backlight driver writes this register (source search), so this is hardware or firmware behaviour, most likely
tied to a display clock or power-domain transition. **Cause not proven.**

Effect on the new driver: at the first load today the panel stayed frozen for 28 s (60 `not latched`) until a backlight
read repaired it. At boot the script writes `bl_power` just before loading the driver, which repairs it by side effect.

Needed in the driver (not done): check `TRIG_CON` at takeover and on a latch timeout while the panel is awake, and
set the enable bit again when it is found cleared.

A logger now records every change of the register with kernel timestamps (`p3s-trigwatch.service`, enabled at boot,
log `/root/slice7/trig-watch.log`). It is a debug aid: remove it when the cause is known.

## Follow-up the same morning (05:40 to 05:50)

- **Fallback check: PASS.** With one digit of `SHA256SUMS` changed and the switch on, the boot logged
  `checksum failed`, `panel KMS did not load, using simpledrm`, loaded the old modules and started Denial in phone mode.
  The switch file stayed. File restored.
- **Trigger experiment on the old stack** (logger running): stopping Denial, `modetest -c`, unloading and reloading the
  old `p3s_dpkms` all left `TRIG_CON` at `0x3061`. So the old driver's unload alone is not the cause either. The
  boot-time reset happened again on both further boots (found at 10.3 s each time).
- **Driver change, "s7b":** `panel_trigger_heal()` in `panel.c` sets the trigger enable bit again when it is found
  cleared: at takeover, at every CRTC start, and when a flip did not latch within 100 ms. Built on the build host
  against merged8a and merged9 (the two builds are byte-identical): `out/extmods-panel-s7b/`, `p3s_dpkms.ko`
  `d08140c3...`, `p3s_dp.ko` unchanged; 0 warnings, checkpatch clean on `panel.c`. Previous source:
  `dp/p3s_dpkms.before-trigheal/`.
- **Self-repair test: PASS.** With modetest flipping at 60 Hz, `TRIG_CON` was written to `0x3070` by hand
  (`/root/slice7/wr.py`). Kernel: `0x... not latched after 100 ms`, then
  `panel: hardware trigger was off (TRIG_CON 0x00003070), switched on again`. One second at 55 Hz, then 60 Hz again.
  With nothing flipping the repair waits for the next flip.
- s7b is now the module in `/root/dp/panel-kms/` (the first build is kept there as `p3s_dpkms.ko.s7`).
- After a Denial session ends on the new driver, the console takes the plane back, so the "module in use" pin of
  finding 1 clears by itself there (`refcnt 0`, checked).
- **My mistake:** one test reboot came at 128 s uptime, before the boot guards had cleared (about 131 s). The next boot
  was a console boot without Denial and with deep idle skipped. Recovered with `systemctl start denial-p3s` and
  `systemctl restart p3s-idle`. Rule: no reboot while `/var/lib/p3s/*.trying` exists.

## Idle power, first numbers (battery gauge, 15 to 20 s averages, Wi-Fi SSH open)

| State | Current |
|---|---|
| Denial idle, screen on at brightness 800 of 2047 | 0.67 to 0.69 A |
| Same, panel asleep | 0.48 to 0.50 A (about 1.8 W) |
| Same, Wi-Fi power saving on | 0.45 A (about 40 mA less) |

The display is about 0.18 A; the rest is the idle floor and is the thing to fix. Seen in a 10 s snapshot: the storage
(UFS) link is always active (no auto-hibernate, no runtime suspend), the PCIe link to the Wi-Fi chip has no ASPM, the
USB controller never runtime-suspends, the little CPU cluster sits at 1.9 to 2.2 GHz while idle, and the new driver's
frame interrupt runs at 60 per second whenever the screen is on. The memory and bus clocks are not scaled at all.

## What changed on the phone

- `/usr/local/bin/p3s-niri-pre`, `p3s-denial-run`, `p3s-denial-dock` replaced by the `staging/panel-kms/` versions
  (old ones kept as `*.before-panel-kms`). The staged `p3s-denial-run` was first merged with today's stale-output
  stopgap, which the staged copy had lost.
- `/etc/p3s/panel-kms` exists: **the new driver is now the boot default.** Back to the old path:
  `rm /etc/p3s/panel-kms; reboot`.
- `/root/slice7/` (test log, `rd.py` register reader, `trigwatch.py`), `p3s-trigwatch.service`.
- Old crash logs moved from pstore to `/root/pstore-old/2026-12-23-0512/`.
- `/root/dp/current` and the boot image are unchanged.

## Not tested

Picture, touch, brightness slider and power-button screen off/on under Denial (owner). Monitor plug and unplug with
one session (steps 7, 10, 11). Fallback when the checksum is wrong. Suspend (the driver has no PM code: do not
suspend). 30 minute soak.
