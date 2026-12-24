# 102. Boot animation: image `bootsplash1`

2026-12-25. Built and packed only. The phone was not contacted by this work; nothing was flashed or booted.
**Neither image has been tried on hardware.** Plan: `plans/boot-splash.md`. Owner's style: `draw` (now the default).

## Defect fixed after the owner's live test
The splash was still alive 4 s after `denial-p3s` started. Kernel source (`drivers/tty/tty_io.c`): `__tty_hangup` swaps the
file operations of every open tty file for `hung_up_tty_fops`, whose ioctls return `-EIO` (`TIOCSPGRP`: `-ENOTTY`).
`denial-p3s.service` has `TTYVHangup=yes`. So the cause is as suspected; that the hangup happened in that live run is
inferred. Now: `tty1` is reopened with `openat()` on a kept `O_PATH` fd of `/dev`; nothing is drawn or changed while the
VT state cannot be read; after `VT_PROCESS` was seen, no mode change or tty write happens (30 s limit and SIGUSR1
included). The 2 s of framebuffer drawing after `VT_PROCESS` stays, as the plan says.

## Source
Branch `boot-splash` from `boot-time`, worktree `src/wt-splash`, commit `4a81a086c`. Not pushed. Changes: `init`
(`start_splash`, `splash_text`), `rescue.conf` (`RESCUE_SPLASH="1"`), `p3s-rescue/src/p3s-splash.c`, `logo_path.h`.
The binary built from the branch copy is byte-identical to `staging/boot-splash/build/p3s-splash` (Arm GNU 14.2.rel1,
`-O2 -Wall -Wextra -static -s`, 663,416 bytes).

## Kernel
<build-host>, `build/v103-bootsplash1-hs`, source `src/wt-merged9` (clean, `96e72a063`, as bootfast2), inputs in
`bootsplash1-in/`, args `-hs exynos2100-p3s-hs`. `.config` differs from bootfast2 only in `loglevel=4` -> `loglevel=3`.
`BUILD_OK EMBED_OK KO_UNCHANGED NO_DEFERRED_TAKEOVER`, all config checks, 0 `warning:` lines.
Build ID `7aaaaeb22453f7e9dc571cfc0e396eb23c3eb38c`.

### Deferred takeover: left off
`FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER` stays unset. From the source: `drm_fb_helper_set_par` is what restores the fbdev
mode, and with deferred takeover fbcon does not call it until the first console text; text is not output to a VT in
`KD_GRAPHICS`, and `init` writes to `/dev/console` at about the same moment the splash starts. Whether a picture would
show depends on that race (inferred). Result: fbcon takes over as today (the path of the owner's live test), so kernel or
init text may show briefly, or the screen be black, before the first splash frame.

## Images (`out/`)
| File | sha256 |
|---|---|
| `boot-v103-bootsplash1-hs.img` | `f1a48cf98f5c20f9e01917ab3969da0a78e9412b32c017aedf374edfe69ff27f` |
| `recovery-v2-bootsplash1-hs.img` | `658cbcce40a109db6e9b8a79b31a9908208a0f0c2b0f6c9001f32f109d15b56a` |

Inside both (not copied to `out/`): `Image` `d56bc22a6b0819f595101dba494bd0a2db7a9cbf918cb448d591e5515fc166e0`,
initramfs `fb96e85079b209b19351a62e1bc9950e889f96b8ef971b186519c9759f13058d`.

Checks: the packing script first reproduces both bootfast2 images byte for byte; 67108864 bytes; unpacked kernel and
ramdisk `cmp` equal; `avbtool verify_image` passes (NONE); `SEANDROIDENFORCE` in recovery; `sha256sum -c SHA256SUMS`
passes (106 lines).

## Differences from bootfast2
- Initramfs, 265 entries: added `usr/bin/p3s-splash` (0755); changed `init`, `etc/rescue.conf`; nothing else.
- `exynos2100-p3s-hs.dtb`, the module tree and the four UFS modules: identical.

## Root filesystem parts
`staging/boot-splash/rootfs/` (see its README): patched `p3s-charge-mode` (SIGTERM, process name checked) and
`p3s-niri-pre` (from `staging/panel-kms`; SIGUSR1), new `p3s-splash-text` and a `getty@tty1` drop-in.

## Tests
| Test | Result |
|---|---|
| `make test` in `staging/boot-splash` (unit; 17 end-to-end, incl. hangup/reopen, limit under `VT_PROCESS`) | pass, 17/17 |
| `test_init.sh` (start/stop functions of the branch `init`, host `sh`) | 10/10 |
| `rootfs/test_charge_mode.py` | 36/36 |
| `test-pcie-init.sh`, `test-gpu-init.sh` on the branch | 23/0, 11/0 |
| `sh -n`: `init`, `p3s-niri-pre`, `p3s-splash-text` | pass |

Not run: BusyBox `ash -n` (no local `busybox`; the command holding a container check was denied by the permission system
and not retried), full `verify.sh`, the arm64 binary of this build, any boot.

## Untested on hardware, look at first
1. Real hangup and reopen at the Denial handover: the splash should be gone about 2 s after `VT_PROCESS`.
2. The splash started from the initramfs: surviving `switch_root`, the `/run` pid file, first frame timing, boot time
   against bootfast2 (the live test saw about 10 % of one CPU).
3. Rescue and telnet mode, and a failed `switch_root`, must show text.
4. Without the rootfs parts installed, charge mode and the splash both draw, and the no-niri path keeps the animation
   for up to 30 s.
5. After charge mode ends, the console is in text mode until Denial starts.

## 2026-12-25: trial of `bootsplash1`, and `bootsplash2`
Owner's trial of `bootsplash1` from recovery: the draw froze half way, then finished, and Denial started (desktop 7.5 s).

Cause: DECON0 `TRIG_CON` had gone back to `0x3070` (trigger off and masked; Finding 2 in
`dp/results/panel-s7-ladder-2026-12-23.md`), so the panel kept its last picture. `systemd-backlight` restored the
brightness at 4.34 s, and the backlight driver switched the trigger on again as a side effect. Why the register goes
back is still unknown. That this is the freeze the owner saw is inferred from the timing, until `bootsplash2` is tried.

Fix: `435cf493e` on `boot-splash`: simpledrm checks the trigger after every plane update and re-arms it (logs
`DECON0 TE trigger was off`, which also gives the time of the drop). Built on <build-host> as `v103-bootsplash2-hs` from
`src/wt-bootsplash2` (`96e72a063` + that commit); `.config` and initramfs identical to `bootsplash1`, 0 warnings.
Images `out/{boot-v103,recovery-v2}-bootsplash2-hs.img`, sums in `out/SHA256SUMS`. Recovery holds it; not booted yet.

### Result, 2026-12-25
Trial of `bootsplash2` from recovery: owner says it looked right. Trigger re-armed at 0.64, 0.73 and 1.22 s; no backlight
repair at 4.3 s any more; desktop 7.5 s. Installed on `boot` (sda13, `29bb7c40...`, read back) and restarted normally:
desktop 7.8 s, trigger re-armed four times (0.55 to 1.26 s), no failed units. Recovery holds the same kernel, so the
build ID (notes sha256 `53813959...`) cannot tell the two partitions apart. Previous image: `boot-v103-bootfast2-hs.img`.

Later the same day: `recovery` rewritten with `recovery-v2-bootfast2-hs.img` (`8a8210b6...`, read back) as the spare;
`boot-splash` pushed to the fork at `435cf493e`.
