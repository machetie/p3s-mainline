# 11. Rescue initramfs, v103 Image with it embedded, boot.img, Arch rootfs image

Built unprivileged. No phone contact. Nothing from `p3s-rescue/` was executed (files were copied or compiled; `build.sh` read as text). **Nothing here has been booted.**

## Outputs (`out/`, also in `out/SHA256SUMS`)

| File | Size (bytes) | sha256 |
|---|---:|---|
| `boot-v103.img` | 67108864 | `0574c4063b15d11b035922af817ca04da9a4eb59b60c54c3d118cdad22540045` |
| `Image-v103-rescue` | 19235328 | `9573e1751d5689ba07b725e5ef28985259fda74b060af64042e97d7d3d2ce14a` |
| `initramfs.cpio.gz` | 4355917 | `7891ea5be2c18aefc8d8b9202db3f59ddd4023dffa443036b4672da40f601254` |
| `exynos2100-p3s.dtb` | 35856 | `a1e482b1ba700e4784acba496eba2d8f403ce3746ff4c97acf573e999da94445` |
| `arch-p3s-root.img` | 8589934592 (sparse, about 2.0 GiB used) | `61a60d6e45fba60c3fc6e1b4805a6442a4b878a1548d551ce0ed8ae366b60fc4` |
| `alpine-apk.sha256` | 1057 | `985e871cd24e246950de87881d7e878db14e7e0593b0da544a5dbc6fb2ab7069` |

SSH key: `keys/p3s_rescue_ed25519` (mode 600, no passphrase), public key authorized for `root` and `rescue` in the initramfs.

Scripts and logs are in `build/v103-rescue/`: `dl.sh`, `verify-apk.py`, `userspace.sh`, `cpio.sh`, `pass2.sh`, `cmpfs.py`, `fix.cmds`, `build-pass1.log`, `build-pass2.log`, `userspace.log`, `cpio.log`, `cpio.contents`.

## Inputs
- Dropbear 2026.94, busybox-static 1.37.0-7ubuntu1 and Arm GNU 14.2.rel1: sha256 matched the recipe (the first two also match `build.sh`).
- 12 Alpine v3.24 apks: all pinned versions were still on the mirror; control checksum (`C:`) and `datahash` verified for each. File hashes are in `out/alpine-apk.sha256`.
- `ArchLinuxARM-aarch64-latest.tar.gz`: md5 `23eec86365b24f7913c403e8f4e8719b` OK; sha256 `42a4eeaa038994ffd31fa173256ef2f0ef511358eeb41b9ea1f8626391b9b319`; GPG **good signature** (dated 2026-08-05) by `68B3537F39A313B3E574D06777193F152BDBE6A6`, which is listed on https://archlinuxarm.org/about/package-signing. Temporary `GNUPGHOME` under `build/v103-rescue/gnupg`.

## Kernel
- `build/v103/.config` copied, built with `LLVM=1` (pass 1, modules), then `INITRAMFS_SOURCE=initramfs.cpio.gz` and `Image dtbs modules` again (pass 2), with `src/wt-v103`.
- Config diff against `build/v103/.config`: only `INITRAMFS_*` lines. Release `7.3.0-p3s-rescue+`, unchanged.
- The `.ko` files are byte-identical before and after pass 2; `usr/initramfs_inc_data` equals the cpio.gz.
- Compiler warnings in pass 1: the same single DTS `-Wcomment` as slice A.
- `build/v103` Image (`614668fa...`) and `.config` unchanged; `src/wt-v103` status clean.

## Initramfs (245 entries, listed from the cpio.gz)
- `/init` git blob `c4366ed98eaaba8f4ee8af170dff2d99bb36d93e` (b35408fd2 applied to a copy), passes `sh -n`.
- `/usr/sbin/dropbear`, `/usr/bin/dropbearkey`, `/root/.ssh/authorized_keys` (0600 root), `/home/<user>/.ssh/authorized_keys` (0600 1000); the key equals the `.pub` in `keys/`.
- `/bin/busybox`, `/usr/bin/sudo` (04755), `/dev/console`, 4 UFS modules in `/lib/modules/p3s/`, 16 modules under `/lib/modules/7.3.0-p3s-rescue+/`.
- The recipe's shared-library closure check passed.
- **No Wi-Fi/BT firmware** (needs the owner's stock firmware; rebuild cpio and Image to add it).

## boot.img
`/usr/bin/mkbootimg --header_version 3 --os_version 11.0.0 --os_patch_level 2026-01 --cmdline "androidboot.selinux=permissive loop.max_part=7"`, kernel = `Image-v103-rescue`, ramdisk = `initramfs.cpio.gz` (ignored by this kernel).
AVB: `avbtool add_hash_footer --partition_size 67108864 --partition_name boot --algorithm NONE --salt <sha256 of unsigned image> --rollback_index 0`.
avbtool is the system one (`android-tools 37.0.1-1`, avbtool 1.4.0, sha256 `5698656733ef5077d62ee30395b5ad34295a0f170fb1ba570026c760ead83782`); the vendored copy was not used.

The flags match `package-bootimg.sh` (no-key branch). `initramfs.cpio.gz` occurs byte for byte inside `Image-v103-rescue` (offset 13913900). Pass 2 log has no `warning:` lines.

Checks:
- `unpack_bootimg`: header v3, os 11.0.0, patch 2026-01, cmdline as above, kernel_size 19235328, ramdisk 4355917; both payloads `cmp` equal.
- `info_image`: footer 1.0, image size 67108864, original size 23601152, algorithm NONE, sha256 hash descriptor for `boot`.
- `verify_image`: hash verified **on a copy named `boot.img`**. On `boot-v103.img` it fails with `FileNotFoundError: 'boot.img'` because avbtool looks up the file by partition name. `packaging/make-initramfs.md` step 6 has this flaw.

### Values to re-read from the owner's stock boot.img
| Value | Used | Why a mismatch could matter |
|---|---|---|
| os_version | 11.0.0 | Upstream default. The bootloader can hand it to the TEE/keymaster; an inconsistent value may affect key access or rollback checks, including after returning to Android. Effect on this phone unknown. |
| os_patch_level | 2026-01 | Same. A level older than stock is the riskier direction. |
| header_version | 3 | Another version would not be parsed as expected; `package-bootimg.sh` requires 3. |
| partition size | 67108864 | If the real `boot` partition differs, the image does not fit or the AVB footer is not at the partition end. |
| cmdline | see above | Kernel ignores it (`CMDLINE_FORCE`); the bootloader may still look for `androidboot.*`. |
| rollback index | 0 | Only relevant if vbmeta verification is on. |

Also open: whether the stock `vbmeta` must be replaced with a verification-disabled one for an `algorithm NONE` boot footer to be accepted.

## Root filesystem image
`mke2fs` 1.47.4 populates from a tar (tested on a throwaway tar: uid/gid, setuid, symlinks, hardlinks kept). Parent directories must appear in the tar. The tarball was gunzipped to `build/v103-rescue/alarm.tar`; image made with `truncate -s 8G` and `mke2fs -t ext4 -L p3s-root -d alarm.tar`.

- Label `p3s-root`, 4096-byte blocks, clean; `e2fsck -fn` passes.
- `/sbin -> usr/bin`, `usr/bin/init -> ../lib/systemd/systemd`, `/usr/lib/systemd/systemd` 0755 root. `/usr/bin/pacman` 0755 uid 0.
- `cmpfs.py` checked mode/uid/gid of 47271 entries: two directories were wrong after `mke2fs` (`/var/log/journal` lost setgid; `/var/lib/tpm2-tss/system/keystore` got mode 0000). Both fixed with `debugfs -w` (`fix.cmds`); 0 mismatches after. Both had POSIX ACLs in the tar.
- `cmpfs2.py`: all 33457 regular file sizes, 10994 symlink targets (304 long ones by length) and 1833 hardlink inodes match; 0 bad. Content sha256 matches for systemd, pacman, bash, `libc.so.6` and `ld-linux-aarch64.so.1` (other file contents not hashed).
- `security.capability` is present on `newuidmap` and `newgidmap`. **POSIX ACLs were not imported** (inferred from the empty `ea_list` on `/var/log/journal`); `systemd-tmpfiles` should restore them at boot.

### Not provisioned: the image is the stock ALARM userland
- Default accounts `alarm`/`alarm` and `root`/`root` (ALARM documentation; hashes present) and `sshd.service` enabled. Change before putting it on any network.
- No authorized key, empty `/etc/fstab`, no `p3s-gadget.service`, udev by-name rule, sleep masking or other items from 10-packaging.md section (c).
- `init` switches to this rootfs by default and then stops the rescue dropbear, so **access after switch_root is not assured**. Hold volume-down at the menu to stay in rescue.
- 8 GiB filesystem; it needs `resize2fs` later (not in the initramfs). `p3s-flash-rootfs` wants size 8589934592 and the sha256 above; recompute if the image is ever mounted or edited.

## Deviations
| Item | Expected | Actual |
|---|---|---|
| Work and download dirs | recipe: `out/initramfs`, `toolchains/`, `build/v103` | `build/v103-rescue/work`, `downloads/`, `build/v103-rescue/` (ownership) |
| Five same-version apks (sudo-rs, e2fsprogs, e2fsprogs-libs, libcom_err, iw) | recipe says sha256 should equal `build.sh` pins | none match. Cause not established; upstream cache names for the Alpine ones carry other checksum prefixes, suggesting different builds. Integrity rests on the v3.24 APKINDEX values (index signature not verified). |
| Other seven apks | versions in `build.sh` | v3.24 versions from `alpine-v3.24.pins` (see 10-packaging.md) |
| Dropbear binaries | upstream leaves debug info | stripped (size, and no host paths) |
| Kernel build identity | recipe sets none | `KBUILD_BUILD_USER/HOST=p3s-rescue`, fixed timestamp, so no host username in the Image (checked) |

## Not verified
- Booting, anything on hardware, flashing, bootloader acceptance of the image.
- dropbear at runtime: it is static glibc and the linker warns about `getpwuid`/NSS. `rescue-menu-keys`, sudo-rs, e2fsck and iw were not run.
- Arch rootfs under this kernel (systemd start, gadget network, console login on ttyGS0).
- The tarball came over plain HTTP; its authenticity rests on the GPG signature.
