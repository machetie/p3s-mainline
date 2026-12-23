# 49. Alternatives to Denial (mobile UI + desktop UI, switch on dock) for p3s

Date: 2026-12-23. Web, package-database and source reading only. Nothing installed or run, no phone contact.
Labels: **[V]** verified from the cited URL, **[I]** inferred from verified facts, **[A]** assumed / not checked.
Nothing below is verified on our hardware. niri shells (Noctalia, DMS, waybar...) are in `45` and `46`; not repeated.

## Verdict

- **Nothing is proven to beat "Denial plus the single-KMS-driver work" or "niri plus Noctalia".** Denial has the only ready-made phone + touch-desktop switch found here. [I]
- **One credible contender: Plasma on KWin.** It can use both cards, is binary on Arch Linux ARM, and its shell can be swapped from Plasma Mobile to Plasma Desktop under a running KWin (`plasmashell --replace --shell-plugin ...`). That would give real mobile and desktop UIs on dock with **no kernel work**, using a small dock hook we write. Not tried by anyone here; heat unknown and likely the worst of the three.
- Only two candidates (Plasma, Phosh) come near the goal, and Phosh has no desktop UI.
- Denial is still 0.7.7 and its multi-card issue is still open ([releases](https://github.com/denialwm/denial/releases), [#298](https://github.com/denialwm/denial/issues/298)). [V]

## 1. Two KMS cards with a separate render node (the deciding factor)

| Compositor (ALARM version) | Both cards in one session | How / catch |
|---|---|---|
| **KWin** 6.8.4 | [V] code, [I] on ours | Adds every KMS card ([drm_backend.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_backend.cpp)); per output: same render node, else GPU copy, else **CPU copy into a dumb buffer** ([drm_egl_layer_surface.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/backends/drm/drm_egl_layer_surface.cpp)). The most fallbacks seen |
| **mutter** 51.2 | [V] code, [I] on ours | Secondary-GPU copy, else zero-copy / primary-GPU copy when the card has no hardware renderer ([meta-renderer-native.c](https://gitlab.gnome.org/GNOME/mutter/-/blob/51.2/src/backends/native/meta-renderer-native.c)) |
| **wlroots** 0.20.3 (phoc, sway, labwc, wayfire) | [V] code, [I] on ours | Secondary cards get a blit renderer created **on that card's fd** ([drm/backend.c](https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/0.20.3/backend/drm/backend.c), [drm/renderer.c](https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/0.20.3/backend/drm/renderer.c)). Needs EGL on simpledrm / `p3s_dpkms` (our Mesa); the pixman fallback cannot import DMA-BUFs, so without EGL the card is lost [I]. Render node: `WLR_RENDER_DRM_DEVICE` ([wlr_renderer.c](https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/0.20.3/render/wlr_renderer.c)) |
| **aquamarine** 0.16.0 (Hyprland) | [V] code, [I] on ours | Secondary renderer on the card's render node or card fd ([DRM.cpp](https://github.com/hyprwm/aquamarine/blob/v0.16.0/src/backend/drm/DRM.cpp)); `AQ_DRM_DEVICES` orders cards |
| **cosmic-comp** (Smithay) | [I] | Opens each device with GBM+EGL; `COSMIC_RENDER_DEVICE` picks the renderer ([device.rs](https://github.com/pop-os/cosmic-comp/blob/epoch-1.2.0/src/backend/kms/device.rs), [mod.rs](https://github.com/pop-os/cosmic-comp/blob/epoch-1.2.0/src/backend/kms/mod.rs)). Read at tag epoch-1.2.0; ALARM ships 1.12.0 |
| **Denial** (Smithay, own backend) | No [V] | One card per session (artifact 45) |
| **Catacomb** | No [I] | A single `output_device` ([udev.rs](https://github.com/catacombing/catacomb/blob/master/src/udev.rs)); archived |
| **Cutie, Maui, Glacier** (QtWayland), **Lomiri** (Mir) | Not checked | Ruled out on packaging or health first |

Pacing on a card without vblank was not checked for any of these (only niri is known to work on ours).

## 2. Candidates

### Plasma Mobile + Plasma Desktop, KWin
- **Stock behaviour:** the mobile shell sets `convergenceModeEnabled` when **outputs > 1** and restores it afterwards ([KScreenOSDProvider.qml](https://invent.kde.org/plasma/plasma-mobile/-/blob/v6.8.4/components/mobileshell/qml/popups/kscreenosd/KScreenOSDProvider.qml)) [V]. The mode gives decorations, centred placement, window moving, tablet mode off ([envmanager/config.h](https://invent.kde.org/plasma/plasma-mobile/-/blob/v6.8.4/envmanager/config.h)) [V]. It does not load desktop panels [I] (request: [bug 506285](https://www.mail-archive.com/kde-bugs-dist@kde.org/msg1071701.html), search listing).
- So in stock form keep the phone panel enabled while docked: with it off there is one output and the mode reverts [I].
- **Shell swap:** `startplasmamobile` only selects the shell through `PLASMA_DEFAULT_SHELL=org.kde.plasma.mobileshell`, then runs `startplasma-wayland` ([startplasmamobile.in](https://invent.kde.org/plasma/plasma-mobile/-/blob/v6.8.4/bin/startplasmamobile.in)) [V]. `plasmashell` accepts `--shell-plugin` and `--replace` ([main.cpp](https://invent.kde.org/plasma/plasma-workspace/-/blob/v6.8.4/shell/main.cpp)) [V]. Apps are clients of KWin, not plasmashell, so windows should survive [I].
- Docked hook (to write) [A]: `plasmashell --replace --shell-plugin org.kde.plasma.desktop`, set the convergence flag and re-apply KWin settings, disable the phone output; reverse on undock. Catches: the auto-convergence code is part of the mobile shell and is gone while docked [I]; `PLASMA_PLATFORM=phone:handset` stays set, so apps may keep phone layouts ([same script](https://invent.kde.org/plasma/plasma-mobile/-/blob/v6.8.4/bin/startplasmamobile.in)) [I]; Plasma Desktop is mouse-first, touch quality unchecked [A].
- **GLES:** KWin 6.8.4 binds `EGL_OPENGL_ES_API` for its context ([eglcontext.cpp](https://invent.kde.org/plasma/kwin/-/blob/v6.8.4/src/opengl/eglcontext.cpp)) [V]. No Vulkan driver needed; `vulkan-icd-loader` is only the loader [I].
- **ALARM:** `plasma-mobile 6.8.4-1`, `plasma-desktop 6.8.4-1`, `plasma-workspace 6.8.4-1`, `kwin 6.8.4-3`, `plasma-keyboard 6.8.4-1`, binary ([extra db](http://mirror.archlinuxarm.org/aarch64/extra/extra.db)) [V].
- Keyboard: plasma-keyboard. Lock without password: turn auto-lock off (`kscreenlockerrc`, `Autolock=false`) [A]. Gestures: swipe navigation and task switcher [A].
- **Dependencies we lack:** links `networkmanager-qt`, `modemmanager-qt`, `plasma-nm`, `plasma-pa`, `powerdevil`; KWin needs `pipewire-session-manager` (same db) [V]. Wi-Fi tiles will not work without NetworkManager [I]; do not enable it (ssh recovery path).
- **Idle:** not measured. 2025 power work included rotation-sensor polling with the display off ([Akademy 2025 slides](https://conf.kde.org/event/9/contributions/288/attachments/148/189/akademy-2025-plasma-mobile-powermanagement.pdf), search listing) [I]. Heaviest stack here [A]. Disable suspend in powerdevil [A].
- Health: KDE, active; 6.8.4 packaged [V].
- **SHIFT:** a one-person Plasma Mobile fork with a fuller convergence mode (dock, tray, tiling), KWin, repo code.marcoallegretti.me/marcoallegretti/shift-shell, early and unfinished; plug detection and packaging not described ([blog](https://marcoallegretti.me/blog/shift-the-third-time-i-tried-convergence/)) [V]. Compile needed [I].

### Phosh / phoc (and docked mode)
- Phone shell. "Docked mode" is not a desktop shell: it turns off auto-maximize and the on-screen keyboard and clears the GTK "is phone" hint ([docked-manager.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/docked-manager.c)) [V].
- Top panel and home are created on the **primary monitor only** ([shell.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/shell.c)) [V]; a second monitor gets background and windows [I].
- **Automatic docking needs a mouse as well as an external display** (`EXT_DISPLAY | POINTER`, [mode-manager.h](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/mode-manager.h)) and a "handset" chassis; unknown chassis never docks ([docked-manager.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/docked-manager.c)) [V]. Setting `CHASSIS=handset` in `/etc/machine-info` would be the remedy [A]. A touch monitor alone does not count [I]. There is a quick-settings button ([quick-settings.ui](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/ui/quick-settings.ui)) [V].
- Built-in panel = DSI/eDP/LVDS ([monitor.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/monitor/monitor.c)). Our `Unknown-1` is not, and a lone non-built-in primary counts as "external display" ([mode-manager.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/mode-manager.c)) [V]; so undocked with a mouse would count as docked, and primary choice may be wrong [I].
- Two cards: wlroots via `wlr_backend_autocreate` ([server.c](https://gitlab.gnome.org/World/Phosh/phoc/-/blob/v0.59.0/src/server.c)) [V]. GLES renderer, no Vulkan driver [I].
- ALARM: `phosh`, `phoc`, `stevia` (keyboard), `phosh-mobile-settings` 0.59.0, `squeekboard` 1.43.1, binary (db) [V].
- Lock: PAM service `phosh` ([auth.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/auth.c)); key `org.gnome.desktop.screensaver lock-enabled` is honoured ([screen-saver-manager.c](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/src/screen-saver-manager.c)) [V]; that false is enough for a root session [A]. Gestures: swipe up for home/overview, down for settings [A].
- Dependencies: `gnome-session` (systemd user session), `libnm`, `libmm-glib`, `upower`, `libpipewire`, `libpulse`, `evolution-data-server` (db) [V]. Shipped unit runs as `User=1000` ([phosh.service](https://gitlab.gnome.org/World/Phosh/phosh/-/blob/v0.59.0/data/phosh.service)) [V]; we need our own for root [I].
- Idle: nothing conclusive [A]. Lighter than Plasma [A]. Health: active [V] (0.59 packaged).

### GNOME Shell (stock) and the mobile branch
- Stock 51.2 is a desktop/tablet shell, no phone UI [I]. Good multi-card (table). Built-in keyboard and touch gestures [A].
- Mobile branch: AUR `gnome-shell-mobile 48` (flagged out of date, 2025-06) plus `mutter-mobile 48`; **compile needed**, three releases behind ([AUR](https://aur.archlinux.org/packages/gnome-shell-mobile)) [V].
- ALARM: `gnome-shell 1:51.2-1`, `mutter 51.2-2` binary; needs `gnome-session`, `libnm`, `upower`, `libpipewire`, `libpulse`, pulls `webkitgtk-6.0` (db) [V].

### COSMIC
- Desktop only. Touch improvements in 1.8, on-screen keyboard in 1.9, usable on the lock screen ([Phoronix](https://www.phoronix.com/news/COSMIC-Epoch-1.9-Released), [linuxiac](https://linuxiac.com/cosmic-desktop-1-8-improves-touchscreen-support-and-steam/)) [I, search summaries]. No phone UI found [A].
- ALARM: `cosmic-session 1.12.0`, `cosmic-osk 1.12.0` binary; needs a `vulkan-driver` package and `switcheroo-control` (db) [V]; risk of CPU rendering in clients [A]. Rejected: no phone UI.

### Lomiri
- Phone + desktop convergence as in Ubuntu Touch [A]. Not in ALARM; AUR has only `lomiri-ui-toolkit` ([AUR](https://aur.archlinux.org/packages?K=lomiri)) [V]. Means compiling a whole stack: rejected [I]. Active in Debian and Rhino Linux ([linuxiac](https://linuxiac.com/rhino-linux-2026-1-released-with-lomiri-desktop-images/), search listing) [I].

### Sxmo (sway / dwm / river)
- Script-and-menu phone environment; docked it is plain tiling sway, no touch desktop [I]. Two cards via wlroots. AUR `sxmo-utils-sway-git`, `wvkbd`, `lisgd` (2023) ([AUR](https://aur.archlinux.org/packages/sxmo-utils-git)) [V]; some compile needed [I]. Active, commits to 2026-12-20 ([log](https://git.sr.ht/~mil/sxmo-utils/log)) [V]. Lock is a screen/input lock without password [A]. Audio/modem assumptions add porting [A]. Rejected.

### Catacomb + Epitaph
- Phone only, single card, **both repositories archived** ([catacomb](https://github.com/catacombing/catacomb), [epitaph](https://github.com/catacombing/epitaph), GitHub API) [V]; not in ALARM/AUR [V]. Rejected.

### Cutie shell
- Phone shell with a QtWayland compositor ([cutie-wlc](https://github.com/cutie-shell/cutie-wlc), commits 2026-11) [V]. Not in ALARM/AUR, compile [V]. No desktop UI found [A]. Rejected.

### Furi / Droidian shell
- Phosh-based, on Halium (Android drivers) [A]; no separate package in AUR [V]. Desktop-mode reports conflict (search only). Treat as Phosh.

### Hyprland + hyprgrass
- No phone UI; you assemble one [I]. Tries GLES 3.2, falls back to 3.0 ([OpenGL.cpp](https://github.com/hyprwm/Hyprland/blob/v0.57.2/src/render/OpenGL.cpp)) [V]; works on ours [A]. `hyprland 0.57.2` binary; hyprgrass is AUR `hyprgrass-git`, **compile**, self-described alpha, active 2026-12-21 ([repo](https://github.com/horriblename/hyprgrass)) [V]. Rejected.

### labwc / wayfire + wf-shell
- Desktop only, no phone shell [I]. `wayfire 0.11.0`, `wf-shell 0.11.0`, `labwc 0.20.3` binary (db) [V]. Keyboard: stevia/squeekboard. Light [A]. No advantage over niri.

### Maui Shell / Cask
- Designed for convergence [A]. AUR `maui-shell-git`, `cask-server-git` last updated 2024 ([AUR](https://aur.archlinux.org/packages/maui-shell-git)); compile [V]. Upstream shows a 2026-12-09 push ([Nitrux/maui-shell](https://github.com/Nitrux/maui-shell)) [V], content not checked. Rejected.

### Nemo / Glacier
- Phone UI [A]. ALARM has only pieces (`glacier-calc`, theme, qml plugins), no home screen (db) [V]. Rejected.

### New in 2026
- SHIFT (above). Noctalia plans its own desktop with compositor "Umbriel" for 2027, no phone UI mentioned ([fosswire](https://fosswire.org/news/noctalia-plans-full-wayland-desktop-environment-for-2027-wit), search) [I]. Xfce's xfwl4 is desktop only ([linuxiac](https://linuxiac.com/xfce-begins-work-on-xfwl4-a-rust-based-wayland-compositor/)) [I]. Search not exhaustive.

## 3. Ranked top 3

Only the first two approach the goal; the third is a filler.
Common to all [A]: first the `pacman -Syu` gate and watchdog steps of artifact 45; preview with `pacman -Sp`; transient unit beside niri, never enabled at boot; start through `mesa-g78-env`; `LIBSEAT_BACKEND=logind`; auto-lock and suspend off; no NetworkManager or ModemManager.

1. **Plasma (Mobile, swapping to Desktop on dock).** `pacman -S --needed plasma-mobile plasma-desktop plasma-keyboard plasma-settings`; unit runs `dbus-run-session startplasmamobile` [A]; order cards with `KWIN_DRM_DEVICES`. **Main risk:** heat and weight on a CPU-copied monitor, plus an untested shell swap we must script. First tests: (a) both outputs light, no llvmpipe; (b) `kwin_wayland` + `plasmashell` idle below 5 % CPU, temperature near niri's; (c) swap the shell with a terminal open and see that it survives.
2. **Phosh/phoc.** `pacman -S --needed phosh phoc stevia phosh-mobile-settings`; own unit running `phosh-session` as root with `WLR_RENDER_DRM_DEVICE=/dev/dri/renderD128`. **Main risk:** no desktop UI; docking needs a mouse or a button, and docked mode disables the on-screen keyboard. First test: phoc log shows both cards initialised.
3. **GNOME Shell stock** (desktop only). `pacman -S --needed gnome-shell gnome-session`; unit runs `dbus-run-session gnome-shell --wayland` [A]; udev tag `mutter-device-preferred-primary` for the primary GPU [A]. **Main risk:** no phone UI at all. Only if desktop touch quality on the monitor matters most.

## 4. Against our two baselines

| | Both cards | Phone UI | Touch desktop UI | Auto switch | Heat risk | Compile |
|---|---|---|---|---|---|---|
| niri + Noctalia | yes (niri) | weak [A] | light [A] | niri + our helper | lowest [A] | no |
| Denial + single-KMS driver | after kernel work | full | full | built in | unmeasured; no damage clips (45) | kernel only |
| Plasma with shell swap | [I] | full | full, mouse-first [A] | our hook | high [A] | no |
| Phosh | [I] | full | none | needs mouse | medium [A] | no |

**Plainly:** neither baseline is beaten on evidence. Keep Denial + single-KMS as the target and niri + Noctalia as the fallback. Run the Plasma trial if the single-KMS driver stalls or is judged too risky to the only working panel output.

## Not verified / gaps
- Everything on the phone: two-card operation, GLES paths, lock as root, idle CPU and temperature of every candidate.
- Exact gestures and lock behaviour per shell (mostly [A]); idle behaviour essentially unmeasured.
- mutter and cosmic-comp on our kmsro cards; pacing without vblank everywhere.
- QtWayland and Mir multi-card ability; Maui's current state.
- COSMIC source read at an old tag.
- Package facts: ALARM aarch64 sync databases from mirror.archlinuxarm.org and the AUR RPC, fetched 2026-12-23.
