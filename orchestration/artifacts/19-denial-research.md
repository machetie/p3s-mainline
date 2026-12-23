# Research: denialwm (all 15 repos), relevance to Arch ARM + niri on SM-G998B (Exynos 2100)

Date: 2026-12-23. Read-only study: shallow clones into the session scratchpad, `gh api`, Mesa sources fetched from gitlab. Nothing built or run. Nothing tested on any device.

Commits the `file:line` references point to:
- denial `b6e73218cd08fccec245b500f27d2e156e3f0633` (2026-12-22)
- phonewave `dfbb300b6f97a89752c9b9233d4975b6eec959ec`
- linux-perpetua `40fbc179b46408a641dc7392c8b9a828f4b75370` (branch `perpetua/v7.3`)
- denial-apps `3c88fe9a66f3ff6f6dd60958cc63d0bfc9525e49`
- niri `c8c137d` (2026-12-22), for comparison
- Mesa: `main` as fetched 2026-12-23 (not the commit any of these projects pins, and not our patched tree)

## Short answer

Denial is a Rust/Smithay Wayland compositor with a Flutter shell, with a desktop mode and a phone mode. The same organisation also maintains a mainline phone kernel (linux-perpetua) and a device layer on Arch Linux ARM (phonewave). Those two matter more to us than the compositor: they support the Pixel 6 (Samsung-derived Tensor gs101, Mali-G78 on Panfrost, display driver separate from the GPU).

## Ranking by usefulness to us

| Rank | Repo | Usefulness | Why |
|---|---|---|---|
| 1 | linux-perpetua | very high | gs101 DECON takeover KMS driver, boot approach, DP alt mode on other phones |
| 2 | phonewave | very high | Mali-G78 Mesa patches, Arch ARM image, session unit, udev rules, zram |
| 3 | denial | medium-high | split display/render handling, touch/OSK/phone+monitor design |
| 4 | droidloom | low-medium | second G78 Mesa patch; Android apps on Linux (optional, later) |
| 5 | denial-apps | low-medium | GPUI phone apps and a touch Polkit dialog, partly tied to Denial |
| 6 | gpui-touch | low | Wayland touch support for GPUI apps |
| 7 | gpui | low | same, plus rendering changes |
| 8 | denial-gaming | low | aarch64 PKGBUILDs for FEX/Wine/DXVK |
| 9 | denial-plugins | none unless we run Denial | shell plugins |
| 10 | flutter | none unless we run Denial | engine fork |
| 11 | skia | none unless we run Denial | graphics fork |
| 12-15 | teto, upaaod, website, .github | none | x86 translation, virtual pet, web site, org profile |

## Inventory (`gh api repos/denialwm/<name>`; licence is GitHub's SPDX field)

| Repo | Description (as published) | Language | Stars | Last push | Fork of | Licence |
|---|---|---|---|---|---|---|
| denial | A smooth, customizable Wayland compositor with glass effects, three window layouts, and settings you can actually click. We got a little carried away. | Rust | 1878 | 2026-12-22 | no | NOASSERTION |
| droidloom | Droidloom - weaving Android into Linux. Run Android Apps inside your Wayland session! Supports arm64 and x86_64 platforms, running arm64-only apps on x86_64 without closed source libraries. | Rust | 952 | 2026-12-21 | no | NOASSERTION |
| linux-perpetua | Linux kernel source tree for mobile devices | C | 93 | 2026-12-22 | torvalds/linux | NOASSERTION |
| teto | Translation Engine with Target Optimization - Droidloom ARM64-to-x86_64 translation, based on Digitalis/Berberis. | C++ | 35 | 2026-12-12 | no | Apache-2.0 |
| phonewave | Device services interfacing mobile devices kernel and applications | Rust | 12 | 2026-12-22 | no | MIT |
| denial-apps | Denial mobile and desktop applications | Rust | 3 | 2026-12-22 | no | NOASSERTION |
| skia | Skia is a complete 2D graphic library for drawing Text, Geometries, and Images. See documentation for contribution instructions. | - | 2 | 2026-09-21 | google/skia | BSD-3-Clause |
| denial-plugins | (none) | Dart | 2 | 2026-12-16 | no | NOASSERTION |
| denial-gaming | PC games on aarch64 Linux: FEX, Wine, DXVK, vkd3d-proton, Steam, and FidelityFX NPU bridge | C | 2 | 2026-12-09 | no | MIT |
| flutter | Flutter makes it easy and fast to build beautiful apps for mobile and beyond | - | 1 | 2026-12-15 | flutter/flutter | BSD-3-Clause |
| gpui-touch | zed's GPUI with Wayland touch (zed-industries/zed#64079) and Denial's touch fixes. Branch: denial/touch-fling-end | Rust | 1 | 2026-12-09 | zed-industries/zed | NOASSERTION |
| .github | Organization profile for Denial and Droidloom | - | 1 | 2026-12-18 | no | - |
| gpui | A GPU-accelerated, open-source UI framework for Rust that combines immediate and retained modes. | Rust | 0 | 2026-12-22 | zed-industries/gpui | NOASSERTION |
| website | (none) | Astro | 0 | 2026-12-22 | no | - |
| upaaod | Cozy zero-dependency Rust virtual pet for Denial OS always-on display, desktop Linux, and Android | Rust | 0 | 2026-12-20 | no | GPL-3.0 |

No wlroots, Smithay or niri fork, greeter repo or postmarketOS repo is in this list.

---

# Repo: denialwm/denial

## 1. What it is, maturity, licence, people
- Rust + Smithay (pinned git rev `24647fc8`, `compositor/Cargo.toml`), Flutter shell, own Vulkan renderer "Stagecraft" with an Impeller GLES fallback (`README.md`, "Under the hood"). XWayland optional. Not wlroots, not an X11 WM.
- Created 2026-07-17, about 1878 stars, 79 forks, 42 open issues and PRs. Public beta. v0.7.4 to v0.7.7 landed 2026-12-17 to 12-22, all marked prerelease, with x86_64 and aarch64 Arch, deb, rpm and apk packages.
- One committer in the contributors API (`doctorlogix`, 1210 commits). README: "built by one developer", with AI models. Issue replies come from a bot account (`synthia-si[bot]`).
- Licence: GPL-3.0-or-later per `LICENSE` and `compositor/Cargo.toml`; the name and logo are trademarks (`LICENSE`).
- Stale doc: `docs/DISTRIBUTION_SUPPORT.md:12-15` says ARM64 binaries are not published; `README.md` (Install) and the release assets show they are.

## 2. DRM/KMS: render device versus display device

**Two separate settings.** `--device` / `DENIAL_DRM_DEVICE` is the KMS card, `--render-device` / `DENIAL_RENDER_DEVICE` the GPU (`docs/GPU_TRANSFER.md`: "The Flutter scene device and the KMS output owner are independent").

**Automatic selection handles the SoC split.** `packaging/arch/denial-session`, `separate_render_device()`:
```sh
  on_platform_bus "$sys_card" || return 0
  for node in "$sys_card"/device/drm/renderD[0-9]*; do
    [[ ! -e "$node" ]] || return 0
  done
  for node in "$DRM_SYSFS"/renderD[0-9]*; do
    if on_platform_bus "$node" && card_device "$node"; then
      return 0
```
Released in 0.6.14 after a Qualcomm report (issue #361). On the Pixel 6, "exynosdrm drives the panel and has no render node; panfrost renders. Denial's launcher finds panfrost's render node itself" (phonewave `devices/oriole/README.md`, "Denial").

**Startup requirements** (`compositor/src/bin/deniald/startup.rs`):
- Line 336: `if !drm.is_atomic() { return Err("the selected DRM device does not expose atomic modesetting") }`.
- Lines 315-334: an independent render node is opened directly, not through libseat.
- Lines 634-663: GBM + EGL on the render fd; a second `GbmDevice::new(drm_fd)` on the KMS card allocates the scanout buffers (line 650). So the KMS card itself must give a working GBM device.
- Lines 667-678: abort if EGL resolves to a different GPU than requested.
- `docs/DISTRIBUTION_SUPPORT.md` (around line 110): "Hardware must expose atomic KMS, GBM/EGL, hardware GLES 3.0 or newer, and a renderable format/modifier shared with every active primary plane."
- Scanout formats are XR30 or XR24 only (`compositor/kms/src/kms_state.rs:109`).
- If the GPU cannot render into the display card's buffer, it renders into its own and copies with GLES, then with a Vulkan LINEAR bridge; "no ... CPU pixel-copy fallback" (`docs/GPU_TRANSFER.md`).

**Software rendering.** `--software-rendering` sets `LIBGL_ALWAYS_SOFTWARE=1` and `MESA_LOADER_DRIVER_OVERRIDE=kms_swrast` (`compositor/src/bin/deniald.rs:436-445`). No pixman renderer (no hit in non-vendored compositor Rust). On a Unisoc `sprd_drm` tablet, llvmpipe needed out-of-tree fixes (no PRIME export, no EGL native fence); upstream took only the crash fix, "the other changes in your fork are not" (issue #406).

**Dumb buffers / simpledrm.** No mention of simpledrm in the code or in issue search. In Denial, dumb buffers are used only for the hardware cursor (`output_scheduler/hardware_cursor.rs:191`). Scanout relies on GBM.

**Missing vblank.** Frames are paced by page-flip events. Stale timestamps are tolerated and logged (`startup.rs:370-396`); period tracking works without hardware sequence numbers (`frame_scheduler.rs`, around line 1419); synchronous commits time out if no event arrives (`kms_pipeline.rs:863`).

**Multiple cards and hotplug.** Exactly one KMS card: the udev handler reacts only to `drm_device_id` (`startup.rs:478-487`). `docs/GPU_TRANSFER.md`: "Multi-card KMS discovery ... [is] separate work". Open issue #298: an external monitor on a second card never appears, while the reporter says niri drives it. **If our DisplayPort ends up as a second KMS device, Denial cannot use it.**

### Would it work better than niri on simpledrm + Panfrost?

**Not established either way. Neither was run. I see no code reason to expect Denial to succeed where niri fails.**

Common ground, from Mesa `main` (inference from source, untested):
- `pipe_loader_drm.c` (around line 182): a driver with no descriptor, such as `simpledrm`, falls back to `kmsro`.
- `kmsro_drm_winsys.c`: kmsro asks for compatible render devices and, for `panfrost`, uses `panfrost_create_kms_dumb_buffer_for_resource` (a dumb buffer on the KMS card shared with the GPU).
- `pipe_loader_get_compatible_render_capable_device_fds`: I read it only as far as the test whether the KMS device is a platform device. The rest of the matching rule is unread.
- So `gbm_create_device(simpledrm card)` should give Panfrost-backed GBM/EGL, not llvmpipe. This is the most important thing to confirm on the phone and it affects both compositors.
- Supporting evidence: oriole pairs a display card with no render node with Panfrost, on a Mesa built with only `freedreno,panfrost`, and Denial opens GBM on the KMS card (`startup.rs:650`). So that pairing works with exynosdrm; simpledrm is the untested difference.

niri (`src/backend/tty.rs`):
- Lines 491-509: primary GPU is `debug.render-drm-device` if set, else udev's primary GPU; if that has no render node it warns "proceeding anyway".
- Lines 812-825: software EGL devices are rejected ("software EGL renderers are skipped"), so no llvmpipe fallback.
- Lines 915-920: a device with no render node of its own allocates on the primary device's GBM.
- Setting to try: `debug { render-drm-device "/dev/dri/renderD128" }` (lines 2928-2970).
- niri #4647: niri can latch onto simpledrm as primary and stick if the kernel later removes it. Relevant if a native display driver replaces simpledrm mid-boot.

Denial: the launcher would pick the simpledrm card for KMS and the Panfrost node for rendering; then it needs atomic KMS, GBM on the KMS card, XR24 shared between EGL and the primary plane, and EGL native fences. It also carries Flutter and a heavy renderer, which may matter with no CPU frequency scaling (not measured).

**Experiment on the phone:** check that `/sys/class/drm/card0/device/subsystem` resolves to `platform`; run `eglinfo -B` (GBM platform) and `kmscube -D /dev/dri/card0`. If the renderer string says Mali/Panfrost, try niri with and without `render-drm-device`, with `RUST_LOG=niri=debug,smithay=debug`.

## 3. Touch and mobile features

**Denial**
- Touch-to-output (`wayland_frontend/input.rs:182-210`): libinput's per-device output name first, else the built-in panel (`DSI-`, `eDP-`, `LVDS-`), else the output matching the touch bounds. A monitor's touch layer therefore needs that per-device name (I did not verify which udev property sets it) or it lands on the phone panel.
- A dark panel's touchscreen is ignored (`input.rs:222-236`).
- Protocols, implemented by Denial itself: text-input-v3 (`wayland_frontend/text_input.rs`), `zwp_input_method_v2` for external input methods (`wayland_frontend/input_method.rs:1,21-29`), `zwp_virtual_keyboard_v1` (`input/virtual_keyboard.rs`; the global name appears in `security_context_tests.rs:227`). Also layer-shell, viewporter, fractional scale, tablet manager (`wayland_frontend/startup.rs:44-61`). So the protocols a third-party keyboard needs exist; I did not check access restrictions or try squeekboard/wvkbd. The default on-screen keyboard is in the Flutter shell.
- Gestures: compositor-owned direct-touch window gestures (`wayland_frontend/touch_gestures.rs:1-6`): bottom-of-window affordance, corner touch targets for one-finger move, multi-finger swipes; fingers joining ones an app already holds stay with the app (lines 23-30). Edge swipe is in `input/edge_swipe.rs` (by filename only). Closed issue #375 is about 3+ finger capture limiting apps to two fingers.
- OSK policy worth copying (`docs/TEXT_INPUT_POLICY.md`): a client touch grants one pending editor activation; focus changes and outside touches revoke it, so programmatic activation does not pop the keyboard.
- Rotation from `iio-sensor-proxy` or their `steinerd` (`orientation_sensor.rs:1`), with lock and a "rotate" offer button (`docs/ROTATION_LOCK.md`).
- Scaling: `wp_fractional_scale_manager_v1`, one integer Xwayland scale (`docs/SCALING.md`).
- Phone + monitor (`docs/PHONE_AND_MONITOR.md`): panel keeps the mobile shell, monitor runs the desktop shell; on-screen keyboard only on the phone; the panel can be turned off, but only after the monitor has delivered a frame with a real scanout time, and is relit after eight flips without one.
- "Input deck": phone as keyboard and touchpad for the monitor (`docs/INPUT_DECK.md`).

**niri, for comparison**
- `input.touch.map-to-output` is one setting for all touch devices: `output_for_touch()` takes no device and falls back to the first output (`src/niri.rs:4263-4269`), and `compute_touch_location` uses it (`src/input/mod.rs:4970-4975`). **With the phone touchscreen and a USB touch monitor together, niri at this commit cannot map each to its own screen.** Needs a niri patch or upstream work.
- layer-shell, text-input, input-method, virtual-keyboard, fractional scale and tablet support are present (`src/niri.rs:2749-2801` and imports at lines 85-119), so external keyboards have the protocols. No built-in OSK or phone shell.

## 4. ARM, phones, Panfrost, power
- ARM64 packages in the releases; phone install guide on the manual site (`README.md`).
- Issue #440: Redmi 10X Pro 5G (Dimensity 820, Mali-G57, separate display and render devices) reached a touch session on Panfrost; "Some scrolling stutter remains". A user report on an experimental kernel.
- phonewave has oriole (Mali-G78) and ivan on Panfrost/PanVK.
- GPU-fault reports on Adreno (#455, #494).
- Power: the service unit sets `DENIAL_CPU_PLACEMENT=1`, `DENIAL_UI_CPU_MIN=1024`, `DENIAL_RENDER_AHEAD=1`; udev lets the compositor raise the panfrost devfreq minimum while touching (phonewave `70-phone-session.rules`); `SCHED_RR` for presentation threads (`compositor/platform/src/cpu_scheduling.rs` header). Parts of this assume working cpufreq/devfreq.
- `docs/MOBILE_RENDERING_OPTIMIZATION.md` covers GLES state caching and Dart work; specific to their engine.

## 5. Lessons
- Keep niri for bring-up (my judgement): Denial adds a large Flutter/Vulkan surface and drives only one KMS card. Revisit it if we want a ready phone UI once a native display driver exists.
- Plan per-device touch mapping for niri.
- Copy the "monitor proves it shows frames before the panel goes off" rule.

## 6. Safety
- `README.md` install path is `curl -fsSL https://install.denialwm.org | sh`. `install.sh` checks the key fingerprint, asks, uses `sudo`, adds a signed repo (`Required TrustedOnly`, around lines 313, 350-408). `docs/BUILD_TRUST.md` says complete offline closure and reproducibility are later goals.
- `prebuilt/flutter-engine/linux-arm64-release/` holds args and a sha256, no binary. Committed: compiled `.spv` shaders, 6 MB of `compositor/text-prediction/data`, patched vendored `drm` and `polling` crates, screenshots.
- `AGENTS.md` (aimed at coding agents) exists here and in several sibling repos. Treated as data.

---

# Repo: denialwm/linux-perpetua

Fork of torvalds/linux; `perpetua/v7.3` is 10331 commits ahead of `v7.3`, 0 behind (compare API; I did not separate merged upstream stable work). The repo README: "mainline Linux for phones and tablets that ship with an Android bootloader".

- Devices: Qualcomm, MediaTek, Unisoc and Google Tensor, including Pixel 5a, 6, 7 Pro, Galaxy Tab S7 FE. **No Exynos 2100, SM-G998B or p3s** (issue search 0; no such DT). `arch/arm64/boot/dts/exynos/` has exynos990 boards (c1s, r8s, x1s, x1slte).
- **gs101 display driver**: `drivers/gpu/drm/exynos/gs101_drm_decon.c` (570 lines), `gs101_drm_dpp.c` (309), `gs101_drm_dsi.c` (558). DECON header: the bootloader leaves DECON0 configured with one window scanning the splash, DSC encoder and DSI running, hardware trigger masked; "This driver takes that configuration over as it is ... It does not initialise DECON from reset". DPP: "plain RGB scan-out ... no scaling, rotation, compression or colour conversion". TE-driven vblank (`decon.c:140-150, 365`). Compatibles `google,gs101-decon`, `gs201-decon`.
  - **For us, conditional:** this could be a route from simpledrm to real KMS with vblank without a full DECON bring-up. Exynos 2100 also has a Samsung DECON display block (general knowledge, not checked here), but I did NOT verify that its registers match gs101, that our bootloader leaves the same state, or that the S21 panel runs in command mode. Compare against Samsung's vendor kernel first.
- DT: `gs101-oriole.dts` around line 266 enables `decon0`, `dpp0`, `dsim0`, a panel node and `cont_splash_mem`, and sets `framebuffer0` for the splash.
- Boot: the kernel carries its own DT and takes memory map, reservations and ramdisk from the bootloader's tree (`ARM64_FDT_HANDOFF`, repo README "Booting"). `devices/arch-linux-arm.md` is a careful generic procedure for Arch ARM on a phone partition, with safety rules and signature checks.
- Touch: the `samsung,s6sy761` binding is present; I found no s6sy792 work (file names and issue titles only). PR #149 (OnePlus 9) matched an "s6sy761" search but its changed files include no touchscreen driver.
- DisplayPort: worked on or reported working on several Qualcomm and MediaTek devices (issue #98, phonewave device READMEs). **Nothing for Exynos/gs101 DP found.** oriole config uses `TYPEC_TCPCI_MAXIM` (the Pixel's Type-C controller, not necessarily ours).
- Contains a `.claude` directory; treated as data.

# Repo: denialwm/phonewave

MIT. Userspace companion to linux-perpetua (README): per-device configuration, services, Arch Linux ARM image builder.

- **Mesa for G78** (`image/recipes/mesa-denial/`): upstream commit `98a55f45` plus
  - `patches/panfrost-add-the-Mali-G78.patch`: `VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G78", ...)` with the G68's values, for product ID 0x9202. Compare with our patch and check our GPU's reported product ID.
  - `patches/panvk-add-Valhall-v9-JM-support.patch`: PanVK on v9 job-manager GPUs (G57/G68/G77/G78). niri does not need Vulkan.
  - `panvk-run-on-Valhall-v11.patch` and two Adreno patches: not relevant.
- `PKGBUILD`: cross-build recipe for aarch64; builds host `mesa_clc`/`vtn_bindgen2` so the phone's Mesa needs no LLVM; `gallium-drivers=freedreno,panfrost`; no llvmpipe. Largely reusable (it sources their `cross.sh`).
- Session: `image/rootfs/usr/lib/systemd/system/denial.service` starts the compositor on tty1 with `PAMName=login`, `LIBSEAT_BACKEND=logind`, `AmbientCapabilities=CAP_SYS_NICE`, `LimitRTPRIO=10`. A template for a greeter-less niri phone session.
- `image/rootfs/usr/lib/udev/rules.d/70-phone-session.rules`: backlight group write, DRM node permissions, devfreq boost. It sets render nodes and the system dma-heap to 0666; do not copy that blindly.
- `services/memory/zram-swap`: zstd zram at half of RAM, `swappiness` 180, `page-cluster` 0.
- `services/cpu/aleph2`: sched_ext scheduler for phone frame deadlines. Needs sched_ext and BTF; later.
- `image/init-boot`: rescue with its own fastboot and a serial shell, drawing the reason for stopping on the bootloader's framebuffer (`image/README.md`). Fits our rescue stage.
- `devices/oriole/README.md`: charging, display, touch, GPU, Wi-Fi, speakers, microphones work; Bluetooth, modem, cameras, suspend do not yet.
- `FEATURES.md`: per-device status table including USB-C video.
- Safety: image scripts and `flash.sh` write partitions for specific phones. Do not run any of it on the S21.

# Repo: denialwm/droidloom
Android 17 apps in Wayland windows without a VM; Arch Linux ARM aarch64 among targets (README). `android/aosp-patches/0042-mesa-panfrost-g78-g710.patch` ("Mesa refuses a GPU its model table does not list, so EGL finds no device") has the same G78 entry as phonewave plus G710. Has `gui/packaging/arch/PKGBUILD.in`. Not needed for bring-up; source not studied.

# Repo: denialwm/denial-apps
GPUI (Rust) apps: messages, calls, camera, settings, polkit, packages, sensors (README). Messages and calls sit on phonewave's `dmail` modem service and sensors on `steinerd`, so they do not carry over unchanged. The Polkit agent has a phone mode as a layer-shell overlay (`apps/polkit/README.md:36`) and relies partly on Denial's own dialog handling.

# Repos: denialwm/gpui-touch and denialwm/gpui
- gpui-touch: 6 commits ahead of zed-industries/zed `main` (937 behind), branch `denial/touch-fling-end`: Wayland touch support for GPUI, end flings when content stops, cancel on `wl_touch.cancel`.
- gpui: 6 ahead of zed-industries/gpui (329 behind): the touch changes plus blur and redraw optimisations, status-bar layout, a touch-serial selection fix.
- Use only if we write touch UI in GPUI.

# Repo: denialwm/denial-gaming
aarch64 PKGBUILDs for FEX, Wine with ARM64EC, DXVK, vkd3d-proton, Steam (README). The README's tests name Adreno devices; G78 adequacy is unknown. Ignore for now.

# Repo: denialwm/denial-plugins
Dart shell plugins (taskbar, window frames, etc.), installed from Git into Denial. Irrelevant to niri.

# Repos: denialwm/flutter and denialwm/skia
flutter `denial/3.50.3` is 1 commit ahead of `flutter:stable` (7 behind): "port Denial engine and framework delta". skia `denial/3.47.5-r1` is 3 ahead of `google:main` (2623 behind): a DMSAA fix for wrapped GL FBOs, highp coordinates for DMSAA loads, fewer allocations. No use unless we build Denial.

# Repos: teto, upaaod, website, .github
- teto: ARM64-to-x86_64 translator for Droidloom (Berberis derivative). The opposite direction to our hardware.
- upaaod: virtual pet for Denial's always-on display.
- website (Astro) and .github (org profile): metadata only, content not read.

---

# Concrete actions for us
1. Check that EGL/GBM on the simpledrm card yields Panfrost via kmsro (experiment above).
2. Diff our Mesa G78 patch against phonewave's; reuse their PKGBUILD ideas.
3. Read the gs101 DECON/DPP takeover driver and check whether the approach carries to Exynos 2100. If it does, it replaces simpledrm.
4. Budget a niri change for per-device touch-to-output mapping before using the USB touch monitor.

## Could not access / not done
- WebFetch of the README returned only a summary; read from the clone instead.
- GitHub issue search with many OR terms failed (HTTP 422); searched term by term. Coverage is limited to the terms listed.
- The first large file-tree output was persisted to a file and not read whole; filtered listings were used.
- denialwm.org, manual.denialwm.org (including the phone install guide), Discord, Reddit: not read.
- Not checked: third-party keyboard attach on Denial; edge-swipe code; full fork commit histories; linux-perpetua commits individually; droidloom source.
- No performance or power measurements; nothing built or run.
