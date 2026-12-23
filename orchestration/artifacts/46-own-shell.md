# 46. Our own minimal shell: feasibility and smallest design

Date: 2026-12-23. Web and source reading only. Nothing built or run, no phone contact.
Labels: **[V]** verified from the cited source, **[S]** from a search listing or a missing grep hit only (weaker), **[A]** my assessment, **[U]** unverified / not checkable here. Unlabelled table cells and design choices are [A].
niri references are tag v26.04, commit `8ed0da44` (`N/` = https://github.com/niri-wm/niri/blob/8ed0da44d974c32c6877d2f4630c314da0717ecb/).

## Verdict [A]

**Realistic, but do not build a whole shell now. Adopt, and write only the missing pieces.**

This reads together with `45-desktop-shell.md`, which recommends: trial Denial (it replaces niri), and if it fails the heat or GPU checks, stay on niri with Noctalia.
- I agree with that order. If Denial passes, an own shell is not needed.
- If we stay on niri: **Noctalia v5** for launcher, notifications, settings and status, plus our own event-driven **`p3sd`** (dock/output daemon) and, if Noctalia is weak on the phone panel, a small **touch control bar**.
- `p3sd` is worth writing now in any niri setup: today's helper polls every 3 s (section 4). Under Denial it is unused.

A full own shell is about 12-16 worker slices, and most of it re-creates code that exists.

**What would change it**
- To "build our own": Denial and Noctalia both fail on heat/idle, or Noctalia is unusable at 480 logical px, or its lock screen cannot be unlocked by touch and cannot be swapped out. Then the design below applies; `p3sd` and the bar are its first slices.
- To "adopt only": Denial passes 45's trial, or Noctalia passes all three, including on the phone panel.

### Noctalia facts beyond artifact 45
- [V] ALARM `extra` has `noctalia 5.8.0-1`, 44 MB installed, no Qt/GTK; depends on libpipewire, wireplumber, polkit, pam (read from a local copy of the ALARM package database; https://github.com/noctalia-dev/noctalia).
- [V] At tag v5.8.0: requests an **EGL client version 2** context (`lib/render/gl_shared_context.cpp:57-60,235-236`), so our GLES 3.1 is enough in principle; has a niri backend (`src/compositors/niri/`); binds `wl_touch` (`lib/wayland/wayland_seat.cpp:265-269`); has a wpa_supplicant D-Bus backend (`src/dbus/network/wpa_supplicant_service.h:17`). That needs wpa_supplicant started with D-Bus (`-u`) [A].
- [V] Lock screen has no built-in on-screen keyboard: https://github.com/noctalia-dev/noctalia/issues/5207 (open, fix PR open). On a touch-only device, keep its lock off until fixed.
- [U] Behaviour without a running pipewire/wireplumber; battery display without upower; idle wakeups; RAM; layout at 480 px. Its system monitor keeps a 1 s history interval (`src/system/system_monitor_service.h:186`); check it can be turned off.
- Trial pass criteria [A]: 10 minutes idle, both screens; near-zero CPU time and context-switch growth, no damage except the clock; launcher and close usable by finger.

## 1. What the shell must contain

| Item | niri 26.04 provides | Client must add | Priority |
|---|---|---|---|
| Status (clock, battery, temp, Wi-Fi) | layer-shell only | bar | must |
| Launcher | nothing | grid of `.desktop` apps | must |
| Switch / close windows by touch | overview; IPC `ToggleOverview`, `CloseWindow`, `FocusWindow`, window events | buttons | must |
| On-screen keyboard toggle | input-method and virtual-keyboard protocols | button calling `sm.puri.OSK0 SetVisible` (as `staging/desktop/p3s-osk` does) | must |
| Brightness | nothing | sysfs write | must (phone panel) |
| Dock/undock | per-output config, `niri msg output NAME on/off`, `PowerOffMonitors` | daemon | must |
| Notifications | layer-shell only | D-Bus server and UI | must, after first slice |
| Lock screen | `ext-session-lock` | UI, touch keypad, auth | must before daily carry |
| Volume | binds only | needs audio first | later |
| Wi-Fi connect UI, OSD, tray, polkit agent, media, wallpaper | - | - | later |

niri facts:
- [V] Touchscreen gestures are few. Mod+finger drag moves a window (`N/src/input/mod.rs:4148-4163`); in the overview, one finger scrolls, long press moves, tap activates (`N/docs/wiki/Overview.md`, `N/src/input/touch_overview_grab.rs`); drag-and-drop edge scrolling works by touch (`N/docs/wiki/Gestures.md`). Multi-finger workspace/view/overview swipes are touchpad only.
- [V] The hot corner is checked only in pointer-motion handlers (`N/src/input/mod.rs` about 2389-2709), not in `on_touch_down` (line 4059). So a touch-only user needs a button (or a hardware-key bind) to open the overview.
- [V] The overview touch grab has no close action. A close button is required.
- [V] niri `main` `docs/wiki/Gestures.md` (read 2026-12-23) has a Touchscreen section listing only Mod+drag move and second-finger tap. Touch swipe PRs are not merged: https://github.com/niri-wm/niri/pull/3180 (open, hardcoded 3-finger, "needs design"), https://github.com/niri-wm/niri/pull/3771 (open draft, configurable).
- [V] Put the bar on the *top* layer so it stays over the overview; a fullscreen window covers the top layer, only *overlay* shows above it (`N/docs/wiki/Layer‐Shell-Components.md`). So the launcher goes on overlay, and fullscreen apps need a small overlay "exit" handle [A].
- [V] Tapping a layer surface takes keyboard focus only if it is `on-demand` (`N/src/niri.rs:6096`, `N/src/input/mod.rs:4173`). With `none`, the bar's close button acts on the still-focused app.
- [V] While locked, input hit-testing returns only the lock surface (`N/src/niri.rs:3297-3319`), so squeekboard cannot be used to unlock. The lock needs its own keypad.
- [V] Event stream sends full state, then updates: windows, workspaces, overview, keyboard layouts, casts, config. It has **no output events** (`N/niri-ipc/src/lib.rs`, `enum Event`; `N/docs/wiki/IPC.md`). Use `wl_registry`/`wl_output` for hotplug.
- [V] One global `touch { map-to-output }` (`staging/desktop/README.md`).

## 2. Toolkit options

Sizes, RAM and wakeups are [A] orders of magnitude; nothing measured. Any event-driven Wayland client can idle at zero; the differences are dependencies, redraw cost and timers hidden in the toolkit.

| Option | Layer-shell / touch | Text, icons | Cross-build from x86_64 | Binary / RSS | GPU | Per-output layouts |
|---|---|---|---|---|---|---|
| **SCTK + wl_shm + tiny-skia + cosmic-text** | [V] layer shell, session lock, touch; `simple_layer` and `session_lock` examples | we wire it; colour emoji via cosmic-text/swash; widgets and hit-testing are ours | easiest: pure Rust with the `xkbcommon` default feature off; static musl | 3-8 MB / 10-30 MB | none | simple: one layout function per surface |
| iced + `iced_exwlshell` | [V] layer shell and session lock; `iced_layershell` deprecated in 0.20; popups experimental (https://github.com/waycrate/exwlshelleventloop). [U] touch | built in | cargo; [U] software renderer | 10-20 MB / 40-100 MB | optional | good |
| libcosmic | [U] through its iced fork | built in | heavy dependency tree | larger | optional | good |
| Slint | [S] no core layer-shell found; request https://github.com/slint-ui/slint/discussions/1765; third-party `layer-shika` | [V] software renderer is western scripts only, no rotate or scale (https://docs.slint.dev/latest/docs/slint/guide/backends-and-renderers/backends_and_renderers/) | cargo plus glue | 5-15 MB | optional | good |
| egui / eframe | [S] winit layer-shell request open (https://github.com/rust-windowing/winit/issues/2582); needs own SCTK glue | basic shaping, weak emoji | cargo | 5-15 MB | normally GL | easy |
| GTK4 + gtk4-layer-shell (gtk4-rs, C, Vala, Python) | [V] Smithay compositors listed (https://github.com/wmww/gtk4-layer-shell); touch native [A] | complete | Python: nothing to build. Rust, C, Vala: aarch64 sysroot or chroot | Python: 60-100 MB RSS | [V] `GSK_RENDERER=cairo` = software (https://docs.gtk.org/gtk4/running.html) | very good |
| Quickshell (QML) | layer shell, PAM, services; [V] uses UPower, PipeWire (https://quickshell.org/about/) | complete (Qt) | [V] packaged, `quickshell 0.3.2` with Qt6; no compile | 100-300 MB | GPU by default | good |
| AGS / Astal | GTK based; [U] not researched | complete | [U] | GTK plus JS | as GTK | good |
| eww | [S] GTK + gtk-layer-shell; [U] touch | GTK | build needed | moderate | no | weak: static yuck layouts |
| C + libwayland | full control | most manual (FreeType/HarfBuzz) | easy with sysroot | smallest | none | manual |

`femtovg` (named in the question) is a GPU (OpenGL) canvas, so it would need EGL setup on top of SCTK; not researched further [U].

[V] `cargo-zigbuild` can pin the glibc version but does not find system headers or libraries for C dependencies (https://github.com/rust-cross/cargo-zigbuild). So C dependencies (libpam, libudev, GTK) mean an ALARM aarch64 chroot under qemu-user, or a copied sysroot. Keep the Rust build pure.

**Pick:** SCTK + tiny-skia + cosmic-text. Python + GTK4 + gtk4-layer-shell is the honest alternative: much less UI code and no cross-compiling, at more RAM and a slower start. Choose it if the owner values effort over "minimal Rust".

## 3. Data sources without the missing daemons

| Data | Source | Event or timer |
|---|---|---|
| Battery/charger | `/sys/class/power_supply/*` | [V] `power_supply_changed()` emits a `KOBJ_CHANGE` uevent (`drivers/power/supply/power_supply_core.c`, torvalds/linux). [U] whether our drivers call it on each percent; add a 60 s fallback |
| Temperature | `/sys/class/thermal/thermal_zone*/temp` | [U] the sysfs doc describes no change events (https://docs.kernel.org/driver-api/thermal/sysfs-api.html). Timer 30 s, stopped when screens are off |
| Phone brightness | `/sys/class/backlight/s6e3had-backlight` (`brightness`, `bl_power`; used by `staging/boot-niri/p3s-outputs`) | write directly (session is root). Non-root: logind `Session.SetBrightness(subsystem,name,value)` (https://www.freedesktop.org/software/systemd/man/latest/org.freedesktop.login1.html) |
| Monitor brightness | [U] none known in our KMS driver | omit |
| Wi-Fi | wpa_supplicant control socket | [V] `ATTACH` then unsolicited `CTRL-EVENT-*` (https://w1.fi/wpa_supplicant/devel/ctrl_iface_page.html). Signal strength: query when the panel opens. [U] ctrl_interface enabled in our config. IP address: netlink |
| Windows/workspaces | `$NIRI_SOCKET` event stream | event |
| Outputs | `wl_registry` | event |
| Screen idle | `ext-idle-notify` (niri delegates it, `N/src/handlers/mod.rs:522`) | event |
| Notifications | own `org.freedesktop.Notifications`: `Notify`, `CloseNotification`, `GetCapabilities`, `GetServerInformation`; signal `NotificationClosed`, optional `ActionInvoked` (http://specifications.freedesktop.org/notification/latest/protocol.html) | event. Lives on the `dbus-run-session` bus, so only apps of this session reach it [A] |
| Audio | none yet | later |

## 4. Recommended architecture (if we build)

**Two processes, one Cargo workspace.**
- `p3sd`: no UI. Owns output switching, panel power and touch mapping. Small, so a UI crash never leaves the phone dark. It reconciles state at start.
- `p3s-shell`: all UI, one `calloop` loop: Wayland, niri socket, uevent netlink, wpa socket, timerfd, D-Bus (zbus in a thread feeding a calloop channel).

Crates: `smithay-client-toolkit` 0.21 (no default features, `calloop` on), `calloop`, `tiny-skia`, `cosmic-text`, `niri-ipc = "=26.4.0"` (follows niri's version, not semver [V] `N/docs/wiki/IPC.md`), `netlink-sys` (uevents without libudev), `rustix`, `freedesktop-desktop-entry`, `freedesktop-icons`, `resvg`, `zbus`, `argon2` (PIN lock).

**Convergence**
- One bar surface per output, created and destroyed on output add/remove.
- Profile from logical width: under 700 = phone (bar 48 px, 3x4 paged grid; buttons: apps, overview, close, previous/next, keyboard, status). Otherwise desktop (bar 56 px, window title, more status, wider grid). Override by output name in config. Do not use touch capability: `wl_seat` reports it per seat, not per output.
- Finger targets at least 44 logical px; act on touch up inside the same target; track slot IDs.

**Event driven rules**
- Draw only on state change; damage only the changed rectangle; request a frame callback only when something is pending.
- One timer to the next minute boundary. No animations or smooth scrolling (paged grid). Set `animations { off }` in niri too: overview zoom on the CPU-copied monitor redraws full frames.
- Buffers (arithmetic): full phone frame 18 MB, full 1080p 8 MB, phone bar (1440x144) 0.8 MB. If the phone launcher feels slow, render at scale 2 with `wp_viewporter`.

**No text fields in the first version.** squeekboard appears automatically only for clients using `text-input-v3` [A]; SCTK appears to wrap only the input-method side [S, `src/seat/input_method*.rs`], so we would write that. Wi-Fi password entry and launcher search come later; a lock uses its own keypad. Physical-keyboard typing needs xkbcommon (a C dependency), so defer.

**Lock:** `ext-session-lock` plus PIN checked against an argon2 hash, to avoid linking libpam. Weaker than PAM; a root session on a test phone only. Alternative: build that one binary in the ALARM chroot with PAM.

**Packaging and start:** a `PKGBUILD` that packages prebuilt aarch64 static binaries (nothing compiled on the phone). Start **both** from `config.kdl` with `spawn-at-startup`, as the current helper is: `NIRI_SOCKET` and `WAYLAND_DISPLAY` exist only inside the niri session, so a plain system unit would not have them. Respawn with a tiny wrapper (`spawn-sh-at-startup` loop with a delay that exits when the niri socket is gone). The loop only waits on the child, so it does not poll.

**Folding in the helper**
`staging/boot-niri/p3s-outputs` runs `niri msg outputs` + `awk` **every 3 s** (`while sleep 3`), which breaks the idle constraint. `p3sd` keeps its behaviour, event driven: on `wl_output` change, if `DP-1` has a mode, turn `Unknown-1` off and set `bl_power` 4; otherwise set 0 and turn it on; focus workspace 1 if nothing is focused.

**Possible docked-touch bugs to check first** [V source for the fallback, U on device]: with `Unknown-1` off, niri cannot find the `map-to-output` target and uses the first output, the monitor (`N/src/niri.rs:3616-3621`).
- If `99-p3s-monitor-touch.rules` (matrix `4 0 1 0 1.012 0`) is installed, monitor touches then land off-screen.
- The phone's own digitizer, under a dark panel, would also map onto the monitor. Pocket or grip touches would click there.
`p3sd` must handle both: neutralise the matrix and set `LIBINPUT_IGNORE_DEVICE` on the phone digitizer while docked (as 45's trial script does for Denial), or map to `DP-1`. [U] what is installed on the phone.

## 5. Effort and first slice (all [A])

A slice is one worker session of about 60 tool calls. On-device checks need the lead and the owner's finger.

| # | Slice | Check |
|---|---|---|
| 0 | Cross-build pipeline; red bar on each output | binary runs on the phone; `niri msg layers` lists it |
| 1 | `p3sd` replaces `p3s-outputs`; fix touch mapping | plug/unplug 5 times; 10 min idle shows no child processes; monitor corners register; phone digitizer ignored when docked |
| 2 | Bar: clock, battery, temp, close, overview; both profiles | close/overview by finger; idle CPU time flat |
| 3 | Launcher grid from `.desktop`, paged, text only | launch foot and one more app on both screens |
| 4 | Icons (PNG/SVG), previous/next, keyboard button | icons render; keyboard toggles |
| 5 | Quick panel: brightness, screen off, reboot/poweroff, idle blank | brightness changes; blanks and wakes by touch |
| 6 | Wi-Fi status | follows AP off/on without a timer |
| 7-8 | Notification server, banner, list | `notify-send` shows, expires, dismisses by touch |
| 9-10 | Lock screen with keypad, idle lock | cannot be bypassed; crash leaves session locked |
| 11 | Text input + Wi-Fi password, launcher search | squeekboard appears; joins a network |
| 12 | Volume (after audio works) | |
| +2-3 | On-device touch and layout fixes | |

**First useful vertical slice:** slices 0, 2, 3 (bar, launcher, close, both sizes): about two or three sessions, slightly more than "one or two" because of the build pipeline and two layouts. With Noctalia adopted, only 0, 1 and possibly a cut-down 2 are needed.

**Risks**
- Touch: no swipe gestures in niri; hit targets, accidental taps, multi-touch slots; fullscreen apps hide the bar.
- Text: cosmic-text layout and font fallback take fiddling; emoji and CJK need installed fonts; font database load costs startup time.
- Cross-build: easy only while every dependency is pure Rust. The first PAM, xkbcommon or libudev need brings in a sysroot.
- Keyboard: layer-shell keyboard interactivity with squeekboard is unverified on the phone; squeekboard chooses its own output and may not show (`staging/desktop/README.md`).
- The lock screen is security code we would own.
- No on-device evidence for any of this.

## Versus Denial

See `45-desktop-shell.md` (details and trial plan).
- Building our own duplicates Denial's shell features (mobile/desktop shell, lock, notifications, launcher, overview, keyboard) in a much smaller form.
- It does not duplicate Denial's compositor: we keep niri.
- [V, per 45] Denial's shell cannot run on niri, so there is nothing to reuse piecemeal.
- Our design's advantage [A]: software-drawn, small damage, works on two KMS devices with niri today. Denial needs one KMS device for both screens to converge, and sends no damage clips (45).

## Gaps
- AGS/Astal, eww touch, libcosmic, iced touch, femtovg: barely or not researched.
- All RAM, size, wakeup and effort figures are estimates.
- Nothing tested on any device.
