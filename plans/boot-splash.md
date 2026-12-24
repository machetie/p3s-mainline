# Boot animation instead of console text (p3s)

Goal: from the Samsung logo to the Denial desktop the phone shows an animation, never console text. It must not slow the
boot (kernel start to desktop is 7.5 s), and text must come back whenever a person needs it.

Facts: panel 1440x3200 at 60 Hz through simpledrm; `/dev/fb0` XRGB8888, stride 5760; fbcon on tty1 (the only VT used);
consoles ttyGS0 and tty0. The embedded initramfs starts at about 0.64 s, switch_root at about 2.6 s, Denial takes tty1
through logind at about 5.6 s and shows its first frame at about 7.5 s. Kernel and initramfs source: `src/wt-bootfast`
(branch `boot-time`). The volume keys are dead: every image is tried from recovery first.

## Program `p3s-splash` (one static aarch64 C file, no libraries beyond libc)
- Black background (OLED, same as the Samsung logo screen). Arch Linux mark in the upper-middle, no text.
- Draws into `/dev/fb0`. mmap goes through deferred I/O (about 20 fps); `pwrite` of the changed row band is flushed at
  once, so prefer that. 30 fps, only the changed band, all masks precomputed or cheap. One thread. Time-based, so a slow
  frame skips instead of slowing the motion. Coverage-based antialiasing.
- Opens tty1, clears it, hides the cursor, sets KD_GRAPHICS. systemd (`TTYReset`) puts tty1 back to KD_TEXT shortly before
  Denial: check the mode every frame, set KD_GRAPHICS again and redraw. The cleared VT keeps such a moment black.
- Starts in the initramfs and lives through switch_root: opens everything it needs first, and its argv[0] starts with `@`.
  Pid file `/run/p3s-splash.pid`.
- Ends: (a) VT_GETMODE reports VT_PROCESS (logind gave tty1 to a session): keep drawing 2 s more (harmless once another
  DRM master has the screen), then exit and leave the VT mode alone; (b) SIGTERM: exit at once, leave the mode alone;
  (c) SIGUSR1, or 30 s without (a): KD_TEXT, cursor on, exit. Any error at start: exit 0 without touching the screen.
- `--style NAME`, and a host mode `--dump DIR --frames N` that writes raw or PPM frames without fb or tty.

## Slice 1: program and previews (laptop only)
Files in `staging/boot-splash/`. Two styles, both a seamless loop with a short fade-in and calm motion:
- `sweep`: the Arch mark fades in white, then a soft band of light passes over it about every 1.8 s; under it a thin
  short line glides to and fro.
- `draw`: the outline of the mark draws itself in about 1.2 s, fills, then breathes slowly in brightness.
The mark comes from the official SVG (`/usr/share/pixmaps/archlinux-logo.svg` on the laptop or the phone's package),
converted at build time into path data or a coverage mask in a generated header; keep the generator script.
Deliver `preview-sweep.mp4` and `preview-draw.mp4` (or gif) at 360x800 from the `--dump` frames, and a contact sheet PNG
of each at full aspect. Host tests: frame timing maths, loop seam, no write outside the band, signal and timeout paths
with a pty or stubs where possible. Report CPU time per frame on the laptop and the size of the static binary.

## Slice 2: integration and image (after the owner picks a style)
1. `init`: start `p3s-splash` right after `/dev` is mounted, unless `RESCUE_SPLASH="0"` in rescue.conf or `p3s.nosplash` on
   the command line. SIGUSR1 when the boot mode is rescue or telnet, and when `try_switch_root` fails.
2. Kernel config: `FRAMEBUFFER_CONSOLE_DEFERRED_TAKEOVER=y` (the Samsung logo stays until something draws) and
   `loglevel=3` instead of 4. Modules must stay byte-identical to merged9.
3. Root filesystem: `p3s-charge-mode` sends SIGTERM before it takes the screen; `p3s-niri-pre` sends SIGUSR1 in `skip()`;
   a niri fallback and a failed Denial must end with text or a session, never a frozen animation.
4. Image `bootsplash1` (boot v3 and recovery v2), checks as in `plans/boot-time.md`, independent review, trial from
   recovery with timings against 7.5 s, then the owner decides about the boot partition.
