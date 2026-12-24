# 100. Review of bootfast1 / bootfast2 (artifact 99)

2026-12-25. Independent check from the final images in `out/`. Phone not contacted, nothing booted or flashed.
Verdict: **approve** for a recovery-partition trial. No blocking defect found.

## Confirmed
- Kernel in each recovery image = kernel in its boot image (bootfast1 `f9e76e04...`, bootfast2 `2800aa14...`, merged9 `93fbb4b1...`); ramdisks equal too.
- Initramfs carved from each kernel: 264 entries, same order, mode, uid, gid, nlink, rdev as merged9. Data differs only in `init`, `etc/rescue.conf`, `usr/bin/rescue-menu`, `usr/bin/rescue-menu-keys`. Shell files equal the branch files; the keys binary is static aarch64, 0755, contains the new strings, identical in both.
- IKCONFIG: bootfast1 identical to merged9 (no noise at all); bootfast2 differs only in `CONFIG_CMDLINE` (`loglevel=8 ignore_loglevel` -> `loglevel=4`). `CMDLINE_FORCE`, `INITRAMFS_FORCE` set. Embedded DTB (42294 bytes) identical.
- Recovery images: 67108864 bytes; header equals merged9's except kernel size, ramdisk size and id (id recomputes correctly); dtb and recovery_dtbo identical; SEANDROIDENFORCE at 33087488; AVB footer NONE / `recovery` / original size 33087504; `verify_image` passes. Boot images pass too. `sha256sum -c` passes for the four new lines.
- Embedded merged9 `init` = branch init at 96e72a063 + `packaging/b35408fd2-init.patch` = commit d40eaf373; its rescue.conf and rescue-menu equal d40eaf373's.
- Embedded aarch64 BusyBox (under qemu-aarch64-static): `ash -n` passes; `sleep 0.1` works; userdata appearing at 0.5 s found at 0.6 s; absent userdata gives up after 19.98 s; failing mount retried once a second; `stop_rescue_daemons` handles empty, unset, stale and TERM-ignoring PIDs.
- Embedded dropbear with `-R` and no key: starts, generates the ed25519 key at first connection, answers ssh-keyscan.
- Embedded menu binary with `--timeout 1.5`: returns rootfs after 1.51 s.
- `test-pcie-init.sh` 23/0, `test-gpu-init.sh` 11/0 (on a copy of HEAD).
- Order in init: gadget, dropbear, UFS insmod, menu.

## Minor, not blocking
1. `init` `_limit=$((_timeout * 10))`: a fractional `P3S_SWITCH_ROOT_TIMEOUT` is an arithmetic error that exits the shell (tried: exit 2), which would be PID 1 on the phone. Nothing in the image sets it (only tests use it, with integers). The 1.5 menu timeout never reaches shell arithmetic.
2. Serial `rescue`/`telnet` is only accepted between 0.4 s and 1.5 s after the menu opens ttyGS0; a person opening the port by hand will likely miss it. Follows from the planned 1.5 s. Held vol-down and SSH remain.
3. The "found ... at Ns" time is taken at the start of the pass (disclosed in 99).

## Not checked
- Any hardware behaviour: S-Boot acceptance, held vol-down through EVIOCGKEY (code review only), UFS probe timing, a blocking insmod before the ACM shell.
- Kernel modules against `modules-v103-merged9.tar.xz`, build IDs, reproduction of the keys binary (no Arm toolchain looked up beyond the standard paths), `p3s-printk.service`, full `verify.sh`, whole-`/init` run.
