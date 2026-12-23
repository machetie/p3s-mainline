# 45. Desktop shell: Denial (denialwm/denial) on p3s

Date: 2026-12-23. No phone contact; nothing built or run. Denial source read at `b6e73218cd08fccec245b500f27d2e156e3f0633` (2026-12-22); its aarch64 package database and `denial` package were downloaded and inspected, not executed. The owner confirmed this is the project meant: "we want to have a mobile UI and a 15.6 inch touchscreen UI".

Labels: **[V]** verified from the cited source, **[I]** inference from verified facts, **[A]** assumption, not checked. All "expected" outputs in the plan are predictions.

`D:` = https://github.com/denialwm/denial/blob/b6e73218/

## Verdict

**Denial is the right UI for the goal, but not yet the right daily session on this phone.** It replaces niri and drives one display card per session. Trial it beside niri, with niri the boot default. No compiling is needed.

Two ways to get "mobile UI undocked, touch desktop on the monitor" (the phone panel is off while docked either way):
- **Cheap, userspace only:** restart the Denial session with the other card and profile on dock and undock (`p3s-denial-run phone|desk`). Open apps close. Untested.
- **Proper, kernel work:** one KMS device owning both panel and DisplayPort. What this adds is windows surviving dock and undock, automatic switching and per-screen touch.

## What Denial is

- **[V]** A Wayland compositor (Rust, Smithay) whose shell and on-screen keyboard are Flutter, loaded by the compositor itself (`deniald --flutter-bundle`). It **replaces niri**; it is not a shell that runs on niri. The launcher refuses to start inside another compositor. [D:README.md](https://github.com/denialwm/denial/blob/b6e73218/README.md), [D:packaging/arch/denial-session](https://github.com/denialwm/denial/blob/b6e73218/packaging/arch/denial-session). The README line "niri users are welcome" means users switching over.
- **[V]** Built in: mobile home, recents, notification shade and quick settings, lock screen, on-screen keyboard, gestures; desktop stacking/tiling/scrolling layouts, launcher, notifications, polkit prompt ([README](https://github.com/denialwm/denial/blob/b6e73218/README.md)).
- **[V]** Public beta, GPL-3.0-or-later, one developer (README). v0.7.4 to v0.7.7 came out 12-17 to 12-22, all marked prerelease (`gh api repos/denialwm/denial/releases`). About 1878 stars (artifact 19).

## Fit against our hardware

| Need | Finding |
|---|---|
| GLES 3.1, no Vulkan | **[V]** Needs hardware GLES 3.0+, atomic KMS, GBM/EGL ([D:docs/DISTRIBUTION_SUPPORT.md](https://github.com/denialwm/denial/blob/b6e73218/docs/DISTRIBUTION_SUPPORT.md)). `DENIAL_NO_VULKAN=1` selects the GLES path ([scene_composer.rs](https://github.com/denialwm/denial/blob/b6e73218/compositor/src/bin/deniald/flutter_runtime/renderer/handler/scene_composer.rs#L48)). No desktop GL or wlroots. **[A]** works on our patched Mesa |
| logind/libseat | **[V]** Uses libseat ([startup.rs:293](https://github.com/denialwm/denial/blob/b6e73218/compositor/src/bin/deniald/startup.rs#L293)); same `LIBSEAT_BACKEND=logind` setup as our niri unit |
| GBM on the display card | **[V]** Denial allocates scanout buffers through GBM on the KMS card itself (`startup.rs:634-663`, artifact 19). **[A]** works on simpledrm or `p3s_dpkms` with patched Mesa; artifact 22 only tested `gbmprobe` on the simpledrm card with stock llvmpipe. **Most likely first failure** |
| Build system | **[V]** Cargo plus Flutter, packaged through `tools/denial-pc` ([PKGBUILD](https://github.com/denialwm/denial/blob/b6e73218/packaging/arch/PKGBUILD)). Not needed: use the binary repo. AUR has only an old `denial-bin` 0.4.4 (2026-09-21) |
| Environment reaches Denial | **[V]** `denial-session` starts `deniald` as its own child, so `mesa-g78-env` is inherited. **[A]** apps launched from the shell inherit it too |
| Settings and polkit apps | **[V]** Both binaries reference `libvulkan.so.1` and `libEGL` (`strings`). **[A]** with only `vulkan-swrast` installed they may render on the CPU (lavapipe); check, and keep Settings closed when not needed |
| aarch64, no on-phone build | **[V]** Signed pacman repo https://packages.denialwm.org/arch/aarch64 holds `denial` 0.7.7-1 (54 MB download, 116 MB installed) and `denial-flutter-engine` (11/28 MB). `deniald` needs at most GLIBC_2.39 and `libinput.so.10`; ALARM has glibc 2.43 and libinput 1.33.1. **[A]** the engine library's needs were not checked |
| Do not install | **[V]** `denial-plugin-manager` (390 MB installed) develops and composes plugins; **[I]** it builds on the device |
| Two display devices | **[V]** **One KMS card per session**: one `--device`, and udev events only for it ([startup.rs:478](https://github.com/denialwm/denial/blob/b6e73218/compositor/src/bin/deniald/startup.rs#L478)). The render node may be separate (`--render-device`). It can drive simpledrm **or** `p3s_dpkms`, never both |
| Phone vs monitor UI | **[V]** The panel is recognised only by connector prefix `DSI-`/`eDP-`/`LVDS-` ([output_policy.rs:17](https://github.com/denialwm/denial/blob/b6e73218/compositor/src/bin/deniald/output_policy.rs#L17)). Ours are `Unknown-1` and `DP-1`, so neither matches. **[I]** With one output the startup profile decides: `DENIAL_SHELL_PROFILE=mobile` or `desktop` ([phone_desk.dart](https://github.com/denialwm/denial/blob/b6e73218/plugins/denial_desktop/lib/src/state/phone_desk.dart)) |
| Convergence (if one card) | **[V]** Phone keeps mobile shell, monitor gets desktop shell, windows move on plug/unplug. Setting "Phone screen" off (`power.phoneScreenWithMonitor`) turns the panel off while docked ([D:docs/PHONE_AND_MONITOR.md](https://github.com/denialwm/denial/blob/b6e73218/docs/PHONE_AND_MONITOR.md)) |
| Keyboard on the monitor | **[V]** Desktop profile alone: keyboard by manual edge gesture, no automatic pop-up. With the phone screen **on** beside the monitor: **no keyboard on the monitor** ([denial_shell.dart:372](https://github.com/denialwm/denial/blob/b6e73218/plugins/denial_desktop/lib/src/core/denial_shell.dart#L372)). With "Phone screen" off, the desktop presentation is forced, so the manual keyboard returns (**[I]** from the same code). For a touch-only monitor, set it off |
| `p3s_dpkms`: no vblank | **[V]** With no vblank the kernel sends each flip at once, stamped `ktime_get()` (`src/wt-extdisp/drivers/gpu/drm/drm_vblank.c:1157-1160`). **[I]** Denial will count these as real scanout times. **[A]** How it paces frames when flips complete instantly; could run faster than 60 Hz while animating |
| CPU-copied damage | **[V]** Denial sets `damage_clips: None` in both KMS plane configs found ([kms_render.rs:158](https://github.com/denialwm/denial/blob/b6e73218/compositor/kms/src/kms_render.rs#L158), `kms_state.rs:3193`). **[I]** `p3s_dpkms` then copies the whole frame (8.3 MB at 1080p, about 500 MB/s at 60 fps) on every commit. The driver does advertise damage clips (`dp/p3s_dpkms/drv.c:354`); **[A]** niri uses them. **This is the main heat risk docked.** **[I]** a still screen does not commit |
| Idle cost | **[V]** 0.7.0 had a shell that never idled (98 C on a laptop), [fixed in 0.7.1](https://github.com/denialwm/denial/issues/394). Still open: [high GPU cost when a client repaints](https://github.com/denialwm/denial/issues/367). **[V]** **Polling [V]:** issue 394 shows the top-bar CPU/GPU meters sample every 2 s, and the healthy 0.6.14 idle still drew a frame about every 2 s. That is against the no-polling rule; **[A]** hiding the meters stops it. **DDC [V]:** an output without a kernel backlight (desk mode) starts libddcutil, which runs a 2 Hz thread ([brightness.rs:86](https://github.com/denialwm/denial/blob/b6e73218/compositor/system-controls/src/system_controls/brightness.rs#L86)). Blur/glass and animation duration are settings (`transparencyMode` off/blur/glass, `durationScale`). Nothing measured on our class of hardware |
| Root | **[V]** No start-up root refusal found by grep for uid checks. **[A]** works as root |
| Wi-Fi tile | **[V]** Optional backends are NetworkManager or iwd ([PKGBUILD](https://github.com/denialwm/denial/blob/b6e73218/packaging/arch/PKGBUILD)); we use wpa_supplicant, so Wi-Fi controls will not work. Do not swap: ssh over Wi-Fi is the recovery path |
| Audio, battery | **[V]** `pipewire-pulse` and `upower` are optional. No audio confirmed on p3s |
| Backlight | **[V]** Kernel backlight supported. DDC starts lazily only for outputs without one ([brightness.rs:86](https://github.com/denialwm/denial/blob/b6e73218/compositor/system-controls/src/system_controls/brightness.rs#L86)). **[A]** blanking simpledrm does not switch off our panel backlight (our `staging/boot-niri/p3s-outputs` writes `bl_power` itself) |
| Mali-G57 report | Artifact 19: issue #440 reached a touch session on Panfrost with some scroll stutter |

## What moving from niri costs

| Our piece | Under Denial |
|---|---|
| `niri-p3s.service` | New unit; launcher is `denial-session` (needs `DENIAL_DRM_DEVICE`, since auto-selection takes the first connected card) |
| `config.kdl` | Dropped. `~/.config/denial/settings.json` and `outputs.conf` |
| `p3s-outputs` (`niri msg`) | Unusable. With only the DP card driven, something else must blank the panel (`bl_power`) |
| Touch `map-to-output` and `99-p3s-monitor-touch.rules` | The udev matrix is a niri workaround and **throws touches off-screen** in a one-output session; neutralise it. In the converged design Denial maps per device (libinput output name, else built-in panel, `wayland_frontend/input.rs:182-236`, artifact 19); niri 26.04 cannot |
| `p3s_dp`/`p3s_dpkms` loading, boot-loop guard | Reused (`p3s-niri-pre` loads the modules) |
| `mesa-g78-env` | Still required, or rendering falls to llvmpipe |
| Dock/undock | Trial: **manual session restart, open apps close**. Today niri does it live |

## Alternatives (on niri)

| Stack | Availability (ALARM aarch64 db, 2026-12-23) | Notes |
|---|---|---|
| **Noctalia 5.8.0** (runner-up) | **[V]** `extra`, binary, 14.7 MB | **[V]** Not Quickshell any more: no Qt/quickshell dependency; [README](https://github.com/noctalia-dev/noctalia-shell/blob/main/README.md) says OpenGL ES and lists niri. **[A]** touch quality, network without NetworkManager, idle cost |
| DankMaterialShell | **[V]** `quickshell` 0.3.2 is in `extra`; no `dms-shell` under the names tried (ALARM, AUR `dms-shell`, `dms-shell-git`) | [README](https://github.com/AvengeMedia/DankMaterialShell) says niri first-class. Install route not established |
| Caelestia | **[V]** AUR 2.6.0; depends on `quickshell-git` (compile) and `networkmanager` | Rejected on both |
| waybar or ironbar + fuzzel + mako/swaync + swaylock | **[V]** all in `extra` | Lowest risk for heat. **[A]** idle near zero if clocks update per minute. Touch needs big CSS targets |
| nwg-panel/drawer/dock, wf-shell | **[V]** in `extra` | nwg-drawer is an app grid. **[A]** behaviour on niri |
| lisgd, sfwbar, wvkbd | **[V]** AUR only (lisgd last modified 2023-12) | lisgd reads raw touch; **[A]** conflicts with our udev matrix |
| anyrun; phosh components | anyrun not in ALARM; phosh not researched | |

squeekboard is installed and in `extra`; wvkbd only matters if squeekboard fails.

## Install plan: Denial trial (phone mode first)

Nothing is compiled. Nothing is enabled at boot. A reboot returns to niri.

**0. Preconditions.** ssh from the laptop works; watchdog armed per `25-watchdog-kernel.md`; on charger; battery above 50 %. A hang here may mean disconnecting the battery, so do not skip. Check: `systemctl is-active niri-p3s` is `active`; `cat /sys/class/thermal/thermal_zone*/temp` all below 65000.

**1. System upgrade first, as its own gate.** This is **not** undone by the uninstall below. Back up what you can, then `pacman -Syu`, reboot, and confirm niri still starts and renders on Panfrost (`grep -c /opt/mesa-g78 /proc/$(pidof niri)/maps` above 0). **[I]** A bump of `llvm-libs` could stop the patched `/opt/mesa-g78` loading; if niri shows llvmpipe or fails, stop here and report.

**2. Repo, key, packages.** Do not pipe `install.denialwm.org` to a shell.
```sh
curl -fsSL -o /root/denial.asc https://packages.denialwm.org/denial-repo-key.asc
gpg --show-keys --with-fingerprint /root/denial.asc   # expect AE41 08FA 5E91 E26B E0EE  331E 0F5B 3AD1 6E02 3091
pacman-key --add /root/denial.asc
pacman-key --lsign-key AE4108FA5E91E26BE0EE331E0F5B3AD16E023091
cp /etc/pacman.conf /etc/pacman.conf.pre-denial
printf '\n[denial]\nSigLevel = Required TrustedOnly\nServer = https://packages.denialwm.org/arch/$arch\n' >> /etc/pacman.conf
```
Fingerprint source: [install.sh:5](https://github.com/denialwm/denial/blob/b6e73218/install.sh#L5). Stop if it differs.

Then `pacman -Sy && pacman -Sp vulkan-swrast denial upower` (preview), then `pacman -S --needed vulkan-swrast denial upower`. `vulkan-swrast` satisfies the `vulkan-driver` dependency. If `-Sy` shows newer system packages, run step 1 again rather than leaving a partial upgrade.
Check: `pacman -Q denial` is `0.7.7-1` or later.

**3. `/usr/local/bin/p3s-denial-run`** (mode 755):
```sh
#!/bin/sh
# usage: p3s-denial-run phone|desk   (start through mesa-g78-env)
set -eu
case "${1:-}" in phone) conn=Unknown-1 profile=mobile ;; desk) conn=DP-1 profile=desktop ;; *) exit 2 ;; esac
card= render=
for c in /sys/class/drm/card*-"$conn"; do [ -e "$c" ] && { n=${c##*/}; card=/dev/dri/${n%%-*}; }; done
for r in /sys/class/drm/renderD*; do
  [ "$(basename "$(readlink -f "$r/device/driver")")" = panfrost ] && render=/dev/dri/${r##*/}
done
[ -n "$card" ] && [ -n "$render" ] || { echo "p3s-denial: no card for $conn or no panfrost" >&2; exit 1; }
if [ "$1" = desk ]; then
  # sorts after 99-p3s-monitor-touch.rules, so the identity matrix wins
  mkdir -p /run/udev/rules.d
  echo 'SUBSYSTEM=="input", KERNEL=="event*", ATTRS{idVendor}=="222a", ATTRS{idProduct}=="0001", ENV{LIBINPUT_CALIBRATION_MATRIX}="1 0 0 0 1 0"' >/run/udev/rules.d/99-zz-p3s-denial.rules
else
  mkdir -p /run/udev/rules.d
  echo 'SUBSYSTEM=="input", KERNEL=="event*", ATTRS{idVendor}=="222a", ENV{LIBINPUT_IGNORE_DEVICE}="1"' >/run/udev/rules.d/99-zz-p3s-denial.rules
fi
udevadm control --reload; udevadm trigger --subsystem-match=input --action=change; udevadm settle
export DENIAL_DRM_DEVICE="$card" DENIAL_RENDER_DEVICE="$render" DENIAL_SHELL_PROFILE="$profile"
export DENIAL_NO_VULKAN=1 DENIAL_NO_RT=1 LANG=C.UTF-8
exec denial-session
```
In desk mode the phone touchscreen stays active and maps to the monitor. To ignore it, add a `LIBINPUT_IGNORE_DEVICE` line matching its name from `libinput list-devices` (**[A]** name unknown).

**4. `/root/.config/denial/outputs.conf`** (format: [D:packaging/arch/outputs.conf](https://github.com/denialwm/denial/blob/b6e73218/packaging/arch/outputs.conf)):
```
scale=Unknown-1,3
scale=DP-1,1
```
**[A]** 3 may make mobile apps large (the mobile profile also scales apps 1.5); try 2.5.

**5. Pre-flight.** `mesa-g78-env env DENIAL_DRM_DEVICE=<phone card> DENIAL_RENDER_DEVICE=/dev/dri/renderD128 DENIAL_SHELL_PROFILE=mobile denial-session --check` from an ssh login. Expected: `ok` lines for DRM device, render device, `render driver panfrost`, profile `mobile`, and `session lifecycle systemd user manager`. It refuses if `WAYLAND_DISPLAY` is set.
Also run `mesa-g78-env /root/gfx/gbmprobe <phone card>` (artifact 22; repeat on the DP card before desk mode). Expected: Mali-G78, not llvmpipe.

**6. Timed first run**, with automatic return to niri:
```sh
systemctl reset-failed denial-p3s denial-back.service denial-back.timer 2>/dev/null
systemd-run --collect --on-active=6min --unit=denial-back systemctl start niri-p3s.service &&
systemctl stop niri-p3s.service &&
systemd-run --collect --unit=denial-p3s -p User=root -p PAMName=login -p TTYPath=/dev/tty1 -p StandardInput=tty \
  -p StandardOutput=journal -p StandardError=journal -p RuntimeMaxSec=300 \
  -p "ExecStopPost=/bin/sh -c 'rm -f /run/udev/rules.d/99-zz-p3s-denial.rules; udevadm control --reload; udevadm trigger --subsystem-match=input --action=change'" \
  -E LIBSEAT_BACKEND=logind -E XDG_SESSION_TYPE=wayland \
  /usr/local/bin/mesa-g78-env /usr/local/bin/p3s-denial-run phone
```
`p3s-niri-pre` refuses a niri start within 120 s of the previous one and gives a console; a second `systemctl start niri-p3s` works. After any earlier return, check `systemctl list-timers` for a leftover `denial-back`.

Checks (predictions):
- `systemctl is-active denial-p3s` is `active`; mobile home on the panel.
- `grep -c /opt/mesa-g78 /proc/$(pidof deniald)/maps` is above 0.
- After opening a terminal in Denial, `grep -c /opt/mesa-g78 /proc/$(pidof foot)/maps` is above 0.
- `journalctl -u denial-p3s` names `Mali-G78` or panfrost, no `llvmpipe`, and "shell and output frames render with GLES".
- Touch: all four corners; keyboard appears on tapping a text field.

**7. First session settings** (in the Settings app; watch temperature and `top` for CPU rendering while it is open, then close it): idle lock **off** (a locked root session with no usable password traps a touch-only user; **[V]** `idleLockEnabled` defaults true, 16 min, [shell_settings.dart:1102](https://github.com/denialwm/denial/blob/b6e73218/packages/denial_flutter_sdk/lib/src/settings/shell_settings.dart#L1102)), idle suspend off (default off), transparency **off**, animation duration to minimum, screen off raised to 2 min for the measurements (mobile default is 30 s). How to wake a blanked screen is uncertain: `staging/desktop/README.md` says it is unknown whether the phone's keys reach libinput. Test manual lock only after `passwd` is set and ssh is open.

**8. Kill criteria** (`systemctl stop denial-p3s; systemctl start niri-p3s`): any zone above 85 C; after 60 s untouched **with the screen still lit** (timeout raised in step 7; else measure at about 20 s), `top -H -p $(pidof deniald)` above 5 % total; idle temperature more than 5 C above niri's; llvmpipe anywhere. Compare niri idle on the same day.

**9. Desk mode**, only if phone mode passes: monitor connected, `ls /sys/class/drm/card*-DP-1` exists, then step 6 with `desk`. First write `4` to `/sys/class/backlight/s6e3had-backlight/bl_power` (write `0` on return). Checks: desktop shell at 1920x1080, monitor touch correct in four corners, keyboard by the manual edge gesture (which edge was not checked). Then the heat test: drag a window and scroll for 60 s, watch temperature and `deniald` CPU, with `-E DENIAL_RENDER_AUDIT=1` added to the `systemd-run` line, to see whether flips exceed 60 per second.

**Fallback:** `systemctl stop denial-p3s; systemctl start niri-p3s`, or reboot.
**Uninstall:** `pacman -Rns denial`, `mv /etc/pacman.conf.pre-denial /etc/pacman.conf`, delete the script and `/root/.config/denial`.

## Next work for the real goal (build host, not the phone)

1. Make one KMS driver own both displays: extend `p3s_dpkms` with a second CRTC that copies into the bootloader framebuffer, connector type DSI (gives `DSI-1`), and remove simpledrm; switch `bl_power` on DPMS. **[I]** Then Denial's `mobile` profile does the whole convergence, per-device touch included. Risk: losing the only working panel output (`27-dp-scanout-design.md`).
2. In the same driver, keep the last frame and copy only changed lines, or get Denial to send `FB_DAMAGE_CLIPS`. Do this if step 9's heat test fails.
3. Then set "Phone screen" off and remove `99-p3s-monitor-touch.rules`; give the monitor's touch device `WL_OUTPUT=DP-1` through udev (**[A]** that this is the property libinput reads for the output name).

If Denial fails the heat or GPU checks: stay on niri and try Noctalia (`pacman -S noctalia`, spawned from `config.kdl` so it inherits the Mesa environment), falling back to waybar + fuzzel + mako.

## Not verified
Anything on the phone; Denial's frame pacing on `p3s_dpkms`; GBM allocation by Denial on either of our KMS cards; Denial as root; the `settings.json` layout; manual.denialwm.org phone guide (not read); detailed idle and touch behaviour of every alternative.
