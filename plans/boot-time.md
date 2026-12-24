# Faster boot: initramfs changes (image `bootfast1`)

Goal: cut the initramfs stage from 6 to 9.4 s (kernel clock at systemd start) to about 3 s, without losing the USB/SSH
rescue path. Build and pack only. Do NOT contact, flash or boot the phone (<phone addresses>).

Measured on merged9 (2026-12-25): dropbear key generation 0.75 s, boot menu 5 s, UFS modules loaded only after the menu,
1 s poll for userdata, 3 x 0.2 s to stop the rescue daemons.

## Base
Branch `boot-time` from `merged9` (`96e72a063`) in a new worktree `src/wt-bootfast` on the laptop. Do not modify any
other worktree, and leave existing files in `out/` alone. Kernel code, DTS and config stay identical to merged9.

## Steps (one commit each, in `p3s-rescue/`)
1. `initramfs/init`, order: load the UFS modules right after the gadget/dropbear `case` block and BEFORE `boot_menu`
   (USB and SSH are still up first; the probe is asynchronous and runs during the menu). Keep the later
   `p3s-blockmap` block, the `p3s.noufs` and `/etc/no-ufs` overrides, and the "gadget unavailable" log line.
2. `initramfs/init`, `start_dropbear`: no eager `dropbearkey` before dropbear starts (`-R` creates the key at the
   first connection). In `rescue` and `telnet` boot mode, create the key and log its public half after the menu, as now.
3. `initramfs/init`, `try_switch_root`: poll every 0.1 s, same 20 s limit in total. BusyBox `sleep 0.1` works
   (`stop_child_pid` uses 0.2). Shell arithmetic is integer only: count tenths. Log lines must still state real
   seconds. The existing env overrides (`P3S_SWITCH_ROOT_TIMEOUT`, in seconds, and `P3S_SWITCH_SLEEP`, incl. `0`)
   are used by tests: keep their meaning. `p3s-blockmap` should not run on every 0.1 s pass (about once a second).
4. `initramfs/init`: stop the rescue daemons together: TERM all four, one 0.2 s sleep, KILL what is left.
5. `src/rescue-menu-keys.c`: a volume-down key that is already held when the menu starts selects rescue mode
   (EVIOCGKEY after opening each device; volume-up or power held must NOT select anything, power is held at power-on).
   Update the header comment and the menu text ("hold vol-down").
6. `initramfs/etc/rescue.conf`: `RESCUE_MENU_TIMEOUT="1.5"`; make sure every consumer copes with a fraction
   (`rescue-menu` prints it, `rescue-menu-keys` uses atof and prints `%.0f`: print `%.1f`).

Existing tests for init and the menu, if any, are under the tree's `p3s-rescue/` or `tests/`: find them, run the ones
that cover these files before and after, and update only what the new behaviour changes.

## Build (host <build-host>, `ssh <build-host>`, see `plans/build-host.md` and `orchestration/artifacts/88-merged9.md`)
Copy the method of `~/s21Ultra/build/v103-merged9-hs/build-merged.sh` into `~/s21Ultra/build/v103-bootfast1-hs/`.
That script embeds /init "exactly as in the v103 initramfs" (`$O/x/init`, `cmp` against `$OLD/work/fix`) and takes the
other files from paths in `cpio.list`: the new init, rescue.conf, rescue-menu and a rebuilt static aarch64
`rescue-menu-keys` must be the ones embedded. Find how `rescue-menu-keys` was compiled in `packaging/make-initramfs.md`.
Pack `out/boot-v103-bootfast1-hs.img` (header v3, as 88) and `out/recovery-v2-bootfast1-hs.img` (as
`orchestration/artifacts/98-recovery-trial-image.md`, header v2).

## Checks that prove it
- `sh -n` and BusyBox `ash -n` on init and rescue-menu; `W=1`-clean compile of the C file.
- Host test of `try_switch_root` through `P3S_INIT_SOURCE_ONLY=1` with stubs: userdata appears after about 0.5 s and is
  found within 0.2 s of that; userdata never appears and the limit is 20 s (or a shorter configured one) in real time.
- `.config` identical to merged9; the kernel modules byte-identical to `out/modules-v103-merged9.tar.xz` (the
  external modules on the phone depend on this); DTB identical.
- The initramfs unpacked from the final Image (not from the build directory) contains the new files; a file-by-file
  diff against the merged9 initramfs lists ONLY init, rescue.conf, rescue-menu, rescue-menu-keys.
- `avbtool verify_image`/`info_image` as in 88 and 98; append hashes to `out/SHA256SUMS`, `sha256sum -c` passes.

## Report
`orchestration/artifacts/99-boot-time.md`: hashes, build IDs (/sys/kernel/notes tells kernels apart; versions are the
same), the diff list, test results, anything skipped. Return at most 200 words. Budget about 60 tool calls; past it,
stop and report what is left.

## Second image: `bootfast2` (added 2026-12-25)
Measured: about 6 ms per console line on the framebuffer, 1.5 to 2 s per boot. After bootfast1 is built and checked,
build `bootfast2` = bootfast1 plus ONE config change: in `CONFIG_CMDLINE` replace `loglevel=8 ignore_loglevel` with
`loglevel=4`. Nothing else in the command line changes (the ramoops, panic, watchdog, console and fbcon parts stay).
Own build directory `~/s21Ultra/build/v103-bootfast2-hs/`, script checks adapted to the new string. Outputs:
`out/boot-v103-bootfast2-hs.img` and `out/recovery-v2-bootfast2-hs.img`. Checks: `.config` differs from merged9 in
`CONFIG_CMDLINE` only; modules, DTB and initramfs byte-identical to bootfast1; the string is in the Image.
The phone restores the level with `staging/boot-time/p3s-printk.service`.
