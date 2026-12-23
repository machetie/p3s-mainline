# 53. Plasma trial on p3s (Plasma Mobile, desktop shell on dock)

Date: 2026-12-23. Prepared off-device. **Nothing here has run on the phone.** Files: `staging/plasma/`.
Labels: **[V]** verified from the linked source or database, **[I]** inferred, **[A]** assumed. "Expected" output is a prediction.

`K:` = https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/ , `W:` = https://invent.kde.org/plasma/plasma-workspace/-/blob/v6.8.4/ , `M:` = https://invent.kde.org/plasma/plasma-mobile/-/blob/v6.8.4/

## What it does, and one limit

- One KWin session on both cards. Monitor plugged: `p3s-plasma-dock` swaps plasmashell to the desktop shell, makes DP-1 primary and blanks the panel backlight. Unplugged: back to the mobile shell. Apps stay open. **[I]**
- **Not possible with stock parts: mobile shell on the panel and desktop shell on the monitor at the same time.** One plasmashell loads one shell package for all outputs ([W:shell/main.cpp](https://invent.kde.org/plasma/plasma-workspace/-/blob/v6.8.4/shell/main.cpp)) **[I]**. While docked the panel is blank.
- Modes (`p3s-plasma-run <mode>`): `auto` (default: both if the DP-1 card exists, else phone), `both`, `single` (one card, session restarts on dock: the fallback), `phone`, `desk`.

## Is both-cards-at-once feasible?

Plausible in code, **hinges on GBM allocation on each card node, untested**.
- `KWIN_DRM_DEVICES` lists several cards; each KMS node is opened, non-KMS nodes skipped ([K:src/backends/drm/drm_backend.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_backend.cpp)) **[V]**.
- Our build configs have `CONFIG_UDMABUF` off (`build/v103*/.config`) **[V local build dirs; check the running kernel in step 3]**. Then KWin has no software device and also opens an EGL device on each card node ([K:drm_gpu.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_gpu.cpp)), and counts all platform-bus devices as compatible, preferring hardware, then the card's own node, then a render node ([K:src/core/gpumanager.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/core/gpumanager.cpp)) **[V]**. Which path follows depends on `gbmprobe` per card ([K:drm_egl_layer_surface.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_egl_layer_surface.cpp)):
  - **Card node gives software EGL or none:** both cards resolve to renderD128. KWin allocates directly on each card's GBM and returns that result, **with no GPU-copy or dumb-buffer fallback** **[V code]**. If allocation or import fails, that output stays dark, and `single`/`desk` use the same path, so they do not help.
  - **Card node gives hardware EGL (kmsro):** each card uses its own node. The first listed card's is primary; the other card gets direct import (same render node), else GPU copy, else CPU copy **[V code]**.
- `p3s_dpkms` is a platform device and sends hotplug events (`dp/p3s_dpkms/drv.c`) **[V local]**, so KWin should see plug and unplug live **[I]**.

## Packages

All in ALARM aarch64 `extra`, binary ([extra.db](http://mirror.archlinuxarm.org/aarch64/extra/extra.db), [core.db](http://mirror.archlinuxarm.org/aarch64/core/core.db), fetched 2026-12-23) **[V]**: `plasma-mobile`, `plasma-desktop`, `plasma-workspace` 6.8.4-1, `kwin` 6.8.4-3, `plasma-keyboard`, `kscreen` 6.8.4-1, `plasma-settings`, `konsole` 26.12.0-1. `maliit-keyboard` is not in the repos; not needed.

Size: full dependency closure 584 packages, 580 MiB download, 2.8 GiB installed (upper bound) **[V]**. Minus what a niri system with build tools probably has: about 344 packages, **350 MiB download, 1.6 GiB installed** **[I]**; step 1 gives the real figure.

Hard dependencies that arrive too: NetworkManager, ModemManager, bluez, PipeWire/WirePlumber, Xwayland, powerdevil, baloo **[V]**.

## 0. Preconditions

ssh from the laptop; watchdog armed (`25-watchdog-kernel.md`); charger; battery above 50 %; every zone below 65000; `denial-p3s` active. `df -h /` shows 4 GB free or more. `cat /etc/systemd/system/p3s-niri-pre.service.d/*.conf` shows `RemainAfterExit=yes` (without it the return to Denial can trip the boot guard).

## 1. Preview (changes nothing)

```sh
mkdir -p /var/tmp/pdb && chmod 755 /var/tmp/pdb && ln -sfn /var/lib/pacman/local /var/tmp/pdb/local
pacman -Sy --dbpath /var/tmp/pdb --logfile /dev/null
pacman -Qu --dbpath /var/tmp/pdb                  # what a full -Syu would upgrade
pacman -Sup --dbpath /var/tmp/pdb --print-format '%n %v %s' $(sed 's/#.*//' packages.txt)
```
**Stop and report** if the upgrade list has: a major bump of `llvm-libs` or `mesa`; `glibc`, `libdrm`, `wayland`, `libinput` or `systemd` changes that you are not prepared to re-test Denial against; a kernel package; `denial` without a matching Flutter engine. Today's repos have `llvm-libs 23.1.7-4`, `mesa 1:26.3.3-1` **[V]**. Also stop on any conflict or "replace" prompt.

## 2. Upgrade (own gate), then install

```sh
pacman -Qq > /root/pkgs.before-upgrade
pacman -Syu          # then reboot; confirm Denial starts on Panfrost before going on
pacman -Qq > /root/pkgs.before-plasma
pacman -S --needed $(sed 's/#.*//' packages.txt)
pacman -Qq | comm -13 /root/pkgs.before-plasma - > /root/pkgs.plasma-added
systemctl mask NetworkManager.service NetworkManager-wait-online.service ModemManager.service
```
Never swap away from wpa/iwd: ssh over Wi-Fi is the recovery path. If `-S` asks for a provider, take `wireplumber`, `mesa`, and the default elsewhere.
Check: `systemctl is-enabled NetworkManager` says `masked`; `systemctl is-enabled sleep.target suspend.target` still `masked`; no display manager enabled.

Copy the files (from the laptop `staging/plasma/`):
```sh
install -m755 p3s-plasma-run p3s-plasma-dock /usr/local/bin/
install -m644 plasma-p3s.service /etc/systemd/system/ && systemctl daemon-reload   # do not enable
```

## 3. Pre-flight

```sh
for c in /sys/class/drm/card*-*; do echo "$c $(cat $c/status)"; done   # Unknown-1, and DP-1
mesa-g78-env /root/gfx/gbmprobe /dev/dri/cardN    # each display card: must say Mali-G78
cat /proc/bus/input/devices | grep -A0 -i -E 'name=.*(sec|s6sy|ILITEK)'   # names contain s6sy761 / ILITEK
ls -l /dev/udmabuf                                 # expected: missing (see feasibility)
command -v kwriteconfig6 kscreen-doctor qdbus6 startplasmamobile dbus-run-session pkill loginctl
```
If the phone touch name does not contain `s6sy761`, fix the two patterns in `p3s-plasma-run`.

## 4. First run: phone mode, 8 minutes, returns to Denial by itself

Monitor unplugged.
```sh
systemctl reset-failed plasma-trial.service plasma-back.service plasma-back.timer 2>/dev/null
systemd-run --collect --on-active=10min --unit=plasma-back /usr/bin/systemctl start denial-p3s.service &&
systemd-run --collect --unit=plasma-trial -p User=root -p PAMName=login -p TTYPath=/dev/tty1 -p StandardInput=tty \
  -p StandardOutput=journal -p StandardError=journal -p RuntimeMaxSec=480 -p TimeoutStopSec=20 \
  -p Conflicts=denial-p3s.service -p Conflicts=niri-p3s.service -p Conflicts=getty@tty1.service \
  -p After=denial-p3s.service -p After=niri-p3s.service -p After=getty@tty1.service \
  -p OnFailure=denial-p3s.service -p "ExecStopPost=+/usr/local/bin/p3s-plasma-run stop" \
  -E LIBSEAT_BACKEND=logind -E XDG_SESSION_TYPE=wayland -E P3S_PLASMA_UNIT=plasma-trial \
  -E 'QT_LOGGING_RULES=kwin_core.debug=true;kwin_wayland_drm.debug=true' \
  /usr/local/bin/mesa-g78-env /usr/local/bin/p3s-plasma-run phone
```
Starting it stops Denial (Conflicts), which also stops Denial's dock watcher (`BindsTo=`) **[V local]**. Early return: `systemctl start denial-p3s`. After any early return run `systemctl stop plasma-back.timer`.
This form follows artifact 45 step 6: it ends at 8 minutes, with a backstop timer at 10. The `+` on `ExecStopPost=` is meant to skip a second PAM login (`p3s-niri-pre` documents that hazard) **[I]**; if `systemd-run` rejects it, nothing has changed. After the return, `pgrep -a 'kwin|plasma|kded|baloo'` must print nothing and `loginctl` shows no leftover tty1 session. The installed unit (`systemctl start plasma-p3s`, mode `auto`, same timer) is for later runs.

The first start may show the Plasma Mobile setup wizard; tap through it. Do not change Wi-Fi in it.

## 5. Checks, phone mode

```sh
. /run/p3s-plasma.env
journalctl -u plasma-trial | grep -E -i 'primary GPU|adding GPU|llvmpipe|software|cpu import|fail'
qdbus6 org.kde.KWin /KWin supportInformation | grep -E -i 'Compositing Type|OpenGL renderer|OpenGL version|Atomic Mode|Geometry|Scale|Name:'
grep -c /opt/mesa-g78 /proc/$(pidof kwin_wayland)/maps /proc/$(pidof plasmashell)/maps
grep -r SceneGraphBackend /root/plasma-home/.config   # must print nothing: else plasmashell fell back to software
top -b -H -n 1 | head -25 ; cat /sys/class/thermal/thermal_zone*/temp
```
- **Renderer:** `OpenGL renderer string` must contain `Mali-G78`, not `llvmpipe` **[I]**. KWin falls back to software without stopping, so always check. Maps counts above 0. `kwin_wayland` carries `cap_sys_nice`; for uid 0 that should not make the loader drop `LD_LIBRARY_PATH` **[I]**; a zero count means it did.
- Open Konsole, run `grep -c /opt/mesa-g78 /proc/$(pidof konsole)/maps`: above 0.
- **Idle:** 60 s untouched, `kwin_wayland` and `plasmashell` each below 5 % CPU in `top -b -n 3 -d 5`.
- **Touch:** tap all four corners (launcher, status bar, nav bar). **Keyboard:** appears in Konsole and hides again.
- **Scale:** 3 on the panel. If cramped, `P3S_SCALE_PHONE=2.5` in `/etc/p3s-plasma.conf`.

## 6. With the monitor (only if phone mode passed)

Plug the monitor, then `cat /sys/class/drm/card*-DP-1/status` = connected. Repeat step 4 with `both` instead of `phone`.
- Journal shows two `adding GPU` lines (logging rules as in step 4) and no `Falling back`; `chose cpu import` means the monitor is CPU-copied: it works, but watch heat.
- `. /run/p3s-plasma.env; kscreen-doctor -o`: Unknown-1 scale 3, DP-1 scale 1, priority 1.
- Desktop shell on the monitor, panel dark, renderer and idle CPU as in step 5.
- While docked in `both`, the phone touchscreen stays live on the dark but enabled panel: keep it face up and untouched.
- **Touch:** four corners on the monitor; taps land under the finger. **Keyboard:** appears on the monitor when a field is tapped.
- **Live swap:** with Konsole open, unplug, wait 15 s (mobile shell on the panel, Konsole alive), plug again. `journalctl -u plasma-trial | grep p3s-plasma-dock`.
- **Heat:** drag a window and scroll for 60 s, watch temperatures.
- If it fails: run `single`, then `desk`.
- Later, separate step: `P3S_PANEL=disable` turns the panel output off while docked instead of only blanking it. Disabling simpledrm is untested and is the only working panel: do it with ssh open and the timer armed.

## Kill criteria

`systemctl start denial-p3s` if: any zone above 85 C (the watcher also does this itself); idle `kwin_wayland` or `plasmashell` 5 % or more; llvmpipe anywhere; panel dark or frozen for 30 s; touch unusable. Hang: wait for the watchdog; reboot returns to the enabled default (nothing Plasma is enabled).

## Knobs (`/etc/p3s-plasma.conf`, none set by default)

| Line | Use when | Source |
|---|---|---|
| `QT_LOGGING_RULES="kwin_core.debug=true;kwin_wayland_drm.debug=true"` | need the GPU and copy-path log lines | category names in [K:utils/common.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/utils/common.cpp) [V] |
| `KWIN_DRM_NO_AMS=1` | atomic commit errors on a card (legacy modesetting) | [K:src/backends/drm/drm_gpu.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_gpu.cpp) [V] |
| `KWIN_DRM_DISABLE_TRIPLE_BUFFERING=1` | stutter or frames queuing on the no-vblank card | [K:src/backends/drm/drm_output.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_output.cpp) [V] |
| `KWIN_DRM_NO_DIRECT_SCANOUT=1` | a fullscreen app shows black or garbage | [K:src/backends/drm/drm_egl_layer.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_egl_layer.cpp) [V] |
| `KWIN_DRM_FORCE_GL_FINISH_PRESENT=1`, `KWIN_DRM_FORCE_GL_FINISH_MGPU_COPY=1` | tearing or half-drawn frames | [K:src/backends/drm/drm_egl_layer_surface.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_egl_layer_surface.cpp) [V] |
| `P3S_DOCK_SHELL=mobile` | keep the mobile shell when docked (stock convergence, [M:KScreenOSDProvider.qml](https://invent.kde.org/plasma/plasma-mobile/-/blob/v6.8.4/components/mobileshell/qml/popups/kscreenosd/KScreenOSDProvider.qml)) | [V] |

No software-cursor switch is set: none was found in KWin 6.8.4's environment reads, and our cards have no cursor plane, so KWin should draw it itself **[I]**.

## Settings the launcher writes (in `/root/plasma-home/.config`)

Auto-lock and lock-on-resume off ([kscreenlockersettings.kcfg](https://invent.kde.org/plasma/kscreenlocker/-/blob/v6.8.4/settings/kscreenlockersettings.kcfg)) **[V]**; dim, screen off, auto suspend and power-button action off ([powerdevilrc](https://invent.kde.org/plasma/powerdevil/-/blob/v6.8.4/PowerDevilProfileSettings.kcfg)) **[V]**; classic (non-systemd) startup ([W:startkde/startplasma.cpp](https://invent.kde.org/plasma/plasma-workspace/-/blob/v6.8.4/startkde/startplasma.cpp)) **[V]**; touch mapping in `kcminputrc` ([K:src/backends/libinput/device.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/libinput/device.cpp)) **[V]**; baloo off, animations 0, blur off, KWallet off, empty session **[A]** (key names not checked in source). With a blank-on-idle setting off, **the panel stays lit for the whole trial**.
Check baloo: `pgrep -a baloo` shows nothing.

## Uninstall

```sh
systemctl start denial-p3s
rm /etc/systemd/system/plasma-p3s.service /usr/local/bin/p3s-plasma-run /usr/local/bin/p3s-plasma-dock
rm -rf /root/plasma-home /var/tmp/pdb; rm -f /etc/p3s-plasma.conf
pacman -Rns plasma-mobile plasma-desktop plasma-workspace kwin plasma-keyboard plasma-settings kscreen konsole
comm -12 /root/pkgs.plasma-added <(pacman -Qq)    # leftovers: review, then pacman -Rns them
systemctl unmask NetworkManager.service NetworkManager-wait-online.service ModemManager.service
systemctl daemon-reload
```
(The `<(...)` line needs bash.) `-Rns` can refuse if something else came to depend on a package. The `-Syu` upgrade is not undone.

## Open risks, ranked

1. **KWin on a card with no vblank (`p3s_dpkms`, simpledrm).** The kernel completes flips at once (artifact 45); KWin's frame scheduling under that is unchecked. Possible: frames faster than 60 Hz, heat, stutter. **[A]**
2. **simpledrm and dpkms as KWin outputs with patched Mesa.** GBM/EGL allocation on the card nodes by KWin is untested; if both cards resolve to renderD128 and direct allocation fails, there is no copy fallback ([drm_egl_layer_surface.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_egl_layer_surface.cpp)) **[V code, I effect]**. `Unknown-1` is not an "internal" output to KWin, so rotation and tablet behaviour may differ **[I]**.
3. **Live shell swap.** Scripted here, done by nobody we know: panels may duplicate, desktop config may not suit 480-wide or blank outputs, and windows may stay on the blank panel after docking. **[A]**
4. **Heat and memory.** Heaviest stack tried; a CPU-copied 1080p output costs about 8 MB per full frame. Memory use unmeasured: record `free -m` against Denial. Plasma desktop is mouse-first on touch. **[A]**
5. **Qt apps as root** and the private `dbus-run-session` bus: portals, KWallet or Flatpak-style features may fail; KWin itself has no root refusal that was looked for. **[A]**
6. **Full upgrade and new daemons** can disturb Denial or the network. Gate in steps 1 and 2.
7. Wi-Fi, mobile data, audio and Bluetooth tiles will not work. **[I]**
8. The launcher re-enumerates the monitor's USB hub and rewrites udev input rules, as Denial's does. A dock during a `phone`-mode run does nothing (by design).

Script checks done off-device: `sh -n` passed; `systemd-analyze verify` reported only the phone-side files and `p3s-niri-pre.service` missing on the laptop. `shellcheck` not available.
