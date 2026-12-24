# 99. Faster boot: `bootfast1` and `bootfast2`

2026-12-25. Built and packed only. The phone was not contacted; nothing was flashed or booted. Plan: `plans/boot-time.md`.
**No time saving has been measured.** Both images are untested on hardware.

## Source
Branch `boot-time` from `merged9` (`96e72a063`), worktree `src/wt-bootfast`. Tip `4c509f812`. Nothing pushed.

| Commit | Content |
|---|---|
| `d40eaf373` | commits `packaging/b35408fd2-init.patch` (see below) |
| `a97696a12` | UFS modules load before the boot menu; ordering asserts in `test-pcie-init.sh`, `test-gpu-init.sh`, `verify.sh` updated |
| `8256c1d80` | dropbear host key created only when needed (rescue/telnet mode, after the menu) |
| `2500c34b4` | userdata poll every 0.1 s, limit by `/proc/uptime`; blockmap and fsck/mount retry about once a second |
| `6f202bf26` | rescue daemons stopped together (`stop_rescue_daemons` replaces `stop_child_pid`) |
| `f337a6d1d` | held volume-down selects rescue; banner prints `%.1f`; menu text |
| `4c509f812` | menu timeout 1.5 s |

**Plan mismatch:** the `/init` embedded in v103 and merged9 is the branch's `init` **plus**
`packaging/b35408fd2-init.patch` (hash `c4366ed98`; the branch had `218f34fce`). Building from the branch file alone would
have dropped that fix (UFS loads even without a gadget). `d40eaf373` fixes this.

## Build
<build-host>, source `src/wt-merged9` (clean, unchanged, `96e72a063`), scripts
`build/v103-bootfast{1,2}-hs/build-merged.sh`, args `-hs exynos2100-p3s-hs`. New initramfs files in
`s21Ultra/bootfast1-in/`, swapped into `cpio.list` by an `awk` step that fails unless exactly 4 entries match.
`rescue-menu-keys` was built on the laptop with Arm GNU 14.2.rel1 (`-O2 -Wall -Wextra -static -s`); the same command
on the merged9 source reproduces the merged9 binary byte for byte. Images packed on the laptop as in 88 and 98; unpacked
header arguments equal those of the merged9 images. Recovery `dtb` and `recovery_dtbo` come from
`out/recovery-v2-merged9-hs.img`.

## bootfast1
| File under `out/` | sha256 |
|---|---|
| `boot-v103-bootfast1-hs.img` | `15975797038dc6429c00afd58c1f524ca0e0da612f508aa17780c63db70a1046` |
| `recovery-v2-bootfast1-hs.img` | `65687321ce188d6288b127709dde1a4a7f87bc5b24539d1ec8bd9b9b3615c1b1` |
| `Image-v103-bootfast1-hs` (not in `SHA256SUMS`) | `f9e76e040713d8d39aefd12106a57fcae73bd4a627d964ee0740e4ff8e5c852d` |
| `initramfs-bootfast1.cpio.gz` (not in `SHA256SUMS`) | `22413c5a3da1a4be5e1ab1566eede3d92f674443378a4e4010e39c1f2cd167d9` |

Build ID (`/sys/kernel/notes`): `a43cb8b11c65b40207a825c9a1e566be1f35d3ba` (merged9: `5992cba994073d5e44dd8e9509709cdd11d3116e`).

- Build: `BUILD_OK EMBED_OK KO_UNCHANGED`, all config checks, 0 warnings, `7.3.0-p3s-rescue+`.
- `.config` identical to merged9; DTB identical; all 24 modules and the module tree identical to
  `out/modules-v103-merged9.tar.xz`.

## bootfast2
bootfast1 plus `loglevel=8 ignore_loglevel` -> `loglevel=4` in `CONFIG_CMDLINE`.

| File under `out/` | sha256 |
|---|---|
| `boot-v103-bootfast2-hs.img` | `b7e02514f80cf399f32e04eb95054777686290cd1fca2f9b19464c48485c5371` |
| `recovery-v2-bootfast2-hs.img` | `8a8210b64513e0c9d99397a5ceb5587f780f164fcc2b3bcd792454971c0e62ba` |
| `Image-v103-bootfast2-hs` (not in `SHA256SUMS`) | `2800aa14d1a930923dc4fe23151770edb5e71fe9268cdcef4e83f7b4b5e7b50a` |

Build ID: `993c791705b5f15d0f07d382ff315f2376e27718`. Initramfs = bootfast1's.

- Build: same results as bootfast1. `.config` differs from merged9 in `CONFIG_CMDLINE` only; DTB, modules and
  initramfs byte-identical to bootfast1.
- New string present in `Image` (3 copies). The old `loglevel=8 ignore_loglevel` still occurs once: it is the DTB's own
  `chosen/bootargs` (`console=tty0 ...`), unchanged from merged9 and overridden by `CONFIG_CMDLINE_FORCE=y`.

## Initramfs diff (both images, unpacked from the final `Image`)
264 entries, same names, modes, owners and link targets as merged9. Content differs only in `init`, `etc/rescue.conf`,
`usr/bin/rescue-menu`, `usr/bin/rescue-menu-keys`; all four equal the branch files and the new binary.

## Packing checks (all four images)
67108864 bytes; kernel and ramdisk `cmp` equal; `avbtool verify_image` pass (NONE), partition `boot` / `recovery`;
`SEANDROIDENFORCE` in the recovery images; `sha256sum -c out/SHA256SUMS` passes (104 lines).

## Tests
| Test | Result |
|---|---|
| `test-pcie-init.sh`, `test-gpu-init.sh` before | 23/0, 11/0 |
| same, after | 23/0, 11/0 (with the new ordering asserts) |
| `sh -n`, BusyBox 1.37.0 `ash -n` (x86, from a local container image) on `init`, `rescue-menu` | pass |
| C compile, Arm 14.2, `-Wall -Wextra -Wshadow -Wundef -Wmissing-prototypes -Wstrict-prototypes` | 0 warnings |
| `try_switch_root`, BusyBox ash, real time | found within 0.05 s of appearing (6 runs); absent: 20.03 s for limit 20, 2.93 s for limit 3; `SLEEP=0` returns at once; failing mount with limit 2: 2.05 s, 4 mount calls |
| `stop_rescue_daemons` | both gone, including one ignoring TERM; 0.21 s; empty call OK |
| `load_ufs_modules`: load order, `p3s.noufs` | pass |
| whole `/init` with stubbed hardware: rootfs, rescue, gadget failure | expected order; host key made only in rescue mode |
| menu, native x86 build, stubbed `EVIOCGKEY` | held vol-down -> rescue at once; held vol-up/power -> timeout -> rootfs after 1.5 s; presses and serial `telnet` as before |
| `verify.sh` UFS and `switch_root` simulations, run on their own | all OK |

One earlier found-device run logged `at 0.0s` although the device appeared late; six repeats logged 0.5 to 0.6 s. The logged
time is that of the start of the pass, so a slow pass can understate it (cause in that run not confirmed).

Not run: full `verify.sh` (needs its own build), anything under qemu (not installed), the arm64 binaries, `dropbear -R`
creating a key on first login (only checked that the binary has the message `Generated hostkey`), any boot.

## Look at before flashing
1. **bootfast2 logging:** with `loglevel=4`, info-level kernel lines stay off the console, probably also out of the
   ramoops console record (inferred, not tested). A hang before `staging/boot-time/p3s-printk.service` runs
   `dmesg -n 8` may leave little log. Try bootfast1 first.
2. `insmod` of the UFS modules now runs before the console shells are spawned. If it blocks, SSH is up but the ACM shell
   is not.
3. Held vol-down is untested on the phone, including how S-Boot treats the key if held from power-on.
4. In rootfs mode (and its fallback to rescue) no host key is logged; it is made at the first SSH connection.
5. The 20 s userdata limit is now real time, so a long `e2fsck` counts against retries.

## Left on <build-host>
`build/v103-bootfast{1,2}-hs`, `bootfast1-in/`, `out/`, `/tmp/bf-ref`, `/tmp/bf-ko`, `/tmp/bf-ko2`.
