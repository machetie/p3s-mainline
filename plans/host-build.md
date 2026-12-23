# Host build for the S21 Ultra (SM-G998B, `p3s`): kernel, boot image, root filesystem

Goal: have everything that can be prepared WITHOUT the phone ready on this Arch Linux x86-64 host, so that when
the phone is connected and unlocked, the only remaining steps are flashing and on-device testing. End goals:
Arch Linux ARM + niri on the phone, then an external display over USB-C.

Background (read these first, they are short where it matters):
- `research/s21-ultra-linux-sources.md` section 4 (plan and the host-role boot bug).
- `orchestration/artifacts/08-omnipha-provenance.md` (what is safe to run on the host and what is not).
- `orchestration/artifacts/06-omnipha-vs-t2s.md` sections 1, 2 and 6.

Trees already on disk (do not re-clone):
- `src/omnipha-linux`  = github.com/omnipha/linux-samsung-s21-exynos2100, shallow, HEAD `c3f0fc2bf`; commit
  `4e96a5b7b1aa420a649e68da7472698141fc5875` ("v103", the best-recorded bootable build) is fetched.
- `src/mainline-v7.3`  = pristine v7.3 (reference only, never build in it).

## Hard rules for every worker
- NEVER run adb, fastboot, heimdall, dd to a device, or anything that talks to a phone. A different phone
  (an S24 Ultra) is attached to this machine.
- No sudo, no pkexec, no package installs with pacman. Use tools already present (clang/lld/llvm 
  binutils, mkbootimg, dtc, bc, flex, bison, bsdtar) or user-local downloads inside `./toolchains/`.
- Do NOT execute scripts under `src/omnipha-linux/p3s-rescue/` on the host. Read them as text. They use sudo,
  SSH keys and the network; one installs a persistent timer.
- Plain kernel `make` in the omnipha tree is allowed (reviewed: host build machinery is identical to v7.3).
- Always build out of tree with `O=` under `./build/`; never leave build products inside `src/`.
- Do not push, publish, or post anywhere. Do not put personal data in any request.
- Stop and report what is left when you pass about 60 tool calls. Final message at most 200 words; long
  output goes to the named report file.

## Slice A: kernel at v103 (owner of `build/v103/`, `toolchains/`, `orchestration/artifacts/09-kernel-build.md`)
1. In `src/omnipha-linux`: `git worktree add ../wt-v103 4e96a5b7b1aa420a649e68da7472698141fc5875`
   (creates `src/wt-v103`). Check: `git -C src/wt-v103 rev-parse HEAD` prints that SHA.
2. Find the p3s defconfig names: `ls src/wt-v103/arch/arm64/configs | grep -i p3s` (expected
   `p3s_rescue_defconfig`).
3. Configure: `make -C src/wt-v103 O=$PWD/build/v103 ARCH=arm64 LLVM=1 p3s_rescue_defconfig`.
   Check: `build/v103/.config` exists and contains `CONFIG_BUILTIN_DTB` and `CONFIG_CMDLINE_FORCE=y`
   (report their values and the forced command line).
4. Build: `make -C src/wt-v103 O=$PWD/build/v103 ARCH=arm64 LLVM=1 -j14 Image dtbs modules`
   (run it in the background with output to `build/v103/build.log`; it takes a while).
   If the LLVM build fails on something compiler-specific (not a missing file), do not patch the kernel:
   download the Arm GNU toolchain `aarch64-none-linux-gnu` x86_64 tarball from developer.arm.com into
   `./toolchains/`, verify its published sha256, and rebuild in `build/v103-gcc` with
   `CROSS_COMPILE=<path>/bin/aarch64-none-linux-gnu-` (no `LLVM=1`). Their CI uses GCC.
5. Checks that prove the slice:
   - `file build/v103*/arch/arm64/boot/Image` reports a Linux ARM64 kernel boot image;
   - the p3s DTB exists under `arch/arm64/boot/dts/` (give its path and size);
   - `find build/v103* -name '*.ko' | wc -l` and whether `ufs-exynos`, `panfrost`, `brcmfmac` are built-in
     or modules (grep `.config`);
   - sha256 of Image and DTB.
6. Report in `09-kernel-build.md`: compiler used, warnings count, any config symbol relevant to our goals and
   its value: `DRM_SIMPLEDRM`, `DRM_PANFROST`, `DRM_UDL`, `USB_XHCI_HCD`, `TYPEC`, `TYPEC_DP_ALTMODE`,
   `USB_DWC3`, `PHY_EXYNOS5_USBDRD`, `CPU_FREQ`, `DRM_DISPLAY_DP_HELPER`, `BLK_DEV_LOOP`, `EXT4_FS`, `F2FS_FS`,
   `CGROUPS`, `NAMESPACES`, `FHANDLE`, `AUTOFS_FS`, `TMPFS_POSIX_ACL` (systemd needs the last six),
   `INPUT_UINPUT`, `HID_MULTITOUCH`.

## Slice B: boot packaging without their scripts (owner of `packaging/`, `orchestration/artifacts/10-packaging.md`)
Read-only analysis first; build only what needs no privileges.
1. Read fully as text: `src/omnipha-linux/p3s-rescue/README.md`, `scripts/build.sh`, `scripts/package-bootimg.sh`,
   `scripts/build-rootfs.sh`, the `initramfs/` directory including its `init`, `p3s-flash-rootfs`,
   `p3s-find-userdata`, and the `p3s-gpu-init` service/script. Use the v103 worktree `src/wt-v103` if slice A
   has created it, else `git -C src/omnipha-linux show 4e96a5b7b:<path>`.
2. Write in `10-packaging.md`: (a) the exact initramfs contents and where each binary comes from (pinned URL
   and hash for Dropbear, BusyBox, Alpine packages); (b) the exact `mkbootimg` invocation (header version,
   base/offsets, page size, os_version/patch level, cmdline, AVB footer command and partition size) so it can
   be reproduced with `/usr/bin/mkbootimg` and the vendored or upstream `avbtool`; (c) what `init` does step
   by step: USB gadget bring-up, address, SSH, the UFS module gate at the `GADGET_STATUS` check (the
   host-role boot bug), how it finds the root filesystem (label `p3s-root` on `userdata`), how it syncs
   modules and firmware into the rootfs, what it expects of the rootfs (`/sbin/init`?), what firmware files
   it expects and from which stock paths (Wi-Fi BCM4389 names, BT), and the exact diff that commit
   `b35408fd2` makes to `init` (fetch that commit: `git -C src/omnipha-linux fetch --depth 1 origin
   b35408fd2`; resolve the full SHA with `gh api repos/omnipha/linux-samsung-s21-exynos2100/commits/b35408fd2
   --jq .sha`); (d) every step in those scripts that needs root or touches the host outside the build tree.
3. Produce `packaging/make-initramfs.md`: a concrete recipe (commands, not yet run) to assemble the same
   initramfs as an unprivileged user with `usr/gen_init_cpio`-style cpio lists or `bsdtar --format=newc`
   with `--uid 0 --gid 0`, including the `b35408fd2` init fix, and to pack `boot.img` from slice A's Image.
   State which downloads are needed and their hashes. Do not download or run them in this slice.
4. Check that proves the slice: every command in the recipe references a file that exists (or a pinned URL),
   and the mkbootimg flags match `package-bootimg.sh` line by line (quote the lines).

## Slice C (after A and B): assemble and verify `boot.img`, base Arch rootfs image (owner of `out/`)
Not to be started until A and B are verified by the lead. Outline only:
- download pinned initramfs inputs, verify hashes, build initramfs, pack `out/boot-v103.img`, verify with
  `unpack_bootimg` that header/cmdline/sizes match and it fits the `boot` partition size;
- `out/arch-p3s-root.img`: ext4, label `p3s-root`, populated from the official Arch Linux ARM aarch64 tarball
  (verify its signature/md5) with `mke2fs -d`, plus a first-boot script that installs niri, a patched mesa,
  an on-screen keyboard and enables sshd and iwd. Packages are installed on the phone, not on the host.

## Slice D (after A): external-display kernel variant (owner of `build/v103-extdisp/`, `patches/`)
- fetch unboundsrv patches 0001 (USB3 host + DP alt-mode entry) and 0002 (cpufreq/thermal), check they apply to
  `4e96a5b7b` in a second worktree, enable `DRM_UDL=m`, `TYPEC_DP_ALTMODE`, rebuild, same checks as slice A.

## Added 2026-12-23: order of the first on-device steps (owner agreed to the wipe; firmware saved first)
- Stock firmware G998BXXSJHZC2 / XSA is on <build-host> at /home/<user>/firmware/G998BXXSJHZC2-XSA (md5 verified);
  stock boot, vendor_boot, dtbo, vbmeta, recovery images are in stock/HZC2-XSA/ on the laptop.
  Stock boot header equals ours (v3, os 11.0.0, patch 2026-01, same cmdline): no change needed to out/boot-v103.img.
- After the unlock and the first boot of out/boot-v103.img into the rescue shell, BEFORE writing any root
  filesystem: read-only dump of `efs`, `sec_efs`, `cpefs` (IMEI and radio calibration; not in any firmware
  package), plus the partition table and the other small partitions, over SSH to the laptop, with checksums,
  two copies. Never write those partitions. Only then write the root filesystem to `userdata`.
