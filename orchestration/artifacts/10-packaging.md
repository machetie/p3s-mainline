# 10. Boot packaging for p3s without their scripts (v103 = 4e96a5b7b1aa)

Read as text only; nothing from `p3s-rescue/` was executed; no device contact. Recipe: `packaging/make-initramfs.md`.
Also written: `packaging/b35408fd2-init.patch`, `packaging/alpine-v3.24.pins`.
Claims are from the source at v103 unless marked **inferred** or **undetermined**. Nothing was built or boot-tested.

## 0. Blocker found: the boot.img ramdisk is ignored

`p3s_rescue_defconfig` sets `CONFIG_INITRAMFS_FORCE=y` (ignore bootloader initramfs) and no `INITRAMFS_SOURCE`; `build/v103/.config` shows the same. Upstream `build.sh` builds modules, makes the cpio, sets `INITRAMFS_SOURCE=initramfs.cpio.gz` and rebuilds `Image`. **Slice A's Image alone has no `/init`.** Recipe step 5 does the second pass (Slice C; it touches `build/v103`).

Related: slice A's `kernel.release` is `7.3.0-p3s-rescue+` (upstream exports `LOCALVERSION=""`, so theirs has no `+`). Harmless if Image and modules stay from one build; do not change it between them.

## (a) Initramfs contents and sources

| Content | Source | Pin |
|---|---|---|
| `/init`, `/etc/{passwd,group,shells,issue,rescue.conf,e2fsck.conf,sudoers,sudoers.d/90-rescue,pam.d/sudo,systemd/network/10-gadget.link}` | tree `p3s-rescue/initramfs/` (`/init` patched with b35408fd2) | git |
| `/usr/lib/p3s-{gadget,pcie,gpu}.sh`, `/usr/bin/rescue-{menu,telnet}` | tree | git |
| `/usr/sbin/p3s-{blockmap,flash-boot,ufs-stress,reboot-recovery,find-userdata,gadget-init,go-rootfs,flash-rootfs,pcie-init,touch-probe,touch-selftest,gpu-init}` | tree `initramfs/usr/sbin` | git |
| `/usr/sbin/p3s-{touch-accept,gpu-accept,wlan-accept,wlan-try}` | tree `p3s-rescue/scripts/*.sh` | git |
| `/usr/bin/rescue-menu-keys` | compiled static from `p3s-rescue/src/rescue-menu-keys.c` | git |
| `/usr/sbin/dropbear`, `/usr/bin/dropbearkey` (static, pubkey only, `localoptions.h`) | dropbear-2026.94.tar.bz2 | sha256 `e098034a843699200c8c977a991fff73159735bf795d5f72ef672c41a6b1ae81` |
| `/bin/busybox` + applet symlinks | busybox-static_1.37.0-7ubuntu1_arm64.deb | sha256 `fcf50794faf920455895d7ef103d1c54b9ebf7f18d2e52982dbf3903b7769592` |
| `/usr/bin/sudo` (04755), musl loader, libpam, pam_permit, libgcc_s | Alpine sudo-rs, musl, linux-pam, libgcc | see below |
| `/sbin/e2fsck`, `fsck.ext4`, libext2fs, libe2p, libcom_err, libblkid, libuuid, libeconf | Alpine e2fsprogs*, libcom_err, libblkid, libuuid, libeconf | see below |
| `/usr/sbin/iw`, libnl-3, libnl-genl-3 | Alpine iw, libnl3 | see below |
| `/lib/modules/p3s/{phy-exynos-ufs,ufshcd-core,ufshcd-pltfrm,ufs-exynos}.ko`, `/lib/modules/<krel>/` | the kernel build | same build as Image |
| `/lib/firmware/brcm{,-p3s}/` (optional) | owner's stock firmware | never committed |
| `/root/.ssh`, `/home/<user>/.ssh/authorized_keys` | owner's public key | |
| `/dev/console` node, `/sbin/init -> /init`, `/sbin/switch_root -> /bin/busybox`, empty mount dirs | cpio list | |

**Alpine pins.** build.sh pins sha256 but gives no URL or branch. On dl-cdn today, five of its versions (musl 1.2.6-r5, linux-pam 1.7.1-r4, libblkid/libuuid 2.42.4-r3, libeconf 0.8.4-r0) were not found on edge, v3.24 or v3.23. The recipe therefore uses one coherent **v3.24** set (`packaging/alpine-v3.24.pins`, verified by APKINDEX checksum): sudo-rs 0.2.15-r0, e2fsprogs(-libs) 1.47.4-r0, libcom_err 1.47.4-r0, iw 6.17-r0 (same versions as upstream), musl 1.2.6-r3, linux-pam 1.7.1-r2, libgcc 15.2.0-r5, libblkid/libuuid 2.42.3-r1, libeconf 0.8.3-r0, libnl3 3.11.0-r0 (differ). Their file sha256 is **undetermined** until downloaded. The index signature was not verified (HTTPS only). Stable branches drop old revisions, so keep the downloaded files.

Upstream's dropbear/busybox files came from a local directory; the recipe's URLs are our choice and answer HTTP 200. Userspace compile needs a cross gcc with static libc (none on host): Arm GNU 14.2.rel1, pinned in the recipe, to go under `toolchains/` (slice A's directory).

## (b) mkbootimg

`package-bootimg.sh` lines 107-114:

```
mkbootimg \
	--kernel "${IMAGE}" \
	--ramdisk "${RAMDISK}" \
	--cmdline "${CMDLINE}" \
	--os_version "${OS_VERSION}" \
	--os_patch_level "${OS_PATCH_LEVEL}" \
	--header_version "${HEADER_VERSION}" \
	-o "${OUTDIR}/boot-unsigned.img"
```

| Parameter | Default (lines) | Note |
|---|---|---|
| header_version | 3 | page size fixed at 4096 by the format |
| base, offsets, pagesize, dtb, board | none passed | DTB is built in (`BUILTIN_DTB_FORCE`) |
| os_version / patch | `11.0.0` / `2026-01` | |
| cmdline | `androidboot.selinux=permissive loop.max_part=7` | kernel ignores it (`CMDLINE_FORCE`) |
| partition size | `67108864` | |
| rollback index | `0` | |

If a stock `boot.img` exists at `$P3S_STOCK_BOOT`, the script **overrides** header version, os_version, patch level, partition size (file size) and cmdline from it, and asserts header 3. The owner's stock values are **undetermined**.

AVB (lines 117, 128-134; the RSA branch at 119-126 is only used if `P3S_AVB_KEY` is set):

```
SALT=$(sha256sum "${OUTDIR}/boot-unsigned.img" | cut -d' ' -f1)
"${AVBTOOL}" add_hash_footer --image ... --partition_size "${PARTITION_SIZE}" --partition_name boot \
    --algorithm NONE --salt "${SALT}" --rollback_index "${ROLLBACK_INDEX}"
```

then `verify_image` and `info_image`. Use `/usr/bin/avbtool` (android-tools 37.0.1; its help lists all these flags), not the vendored copy. `/usr/bin/mkbootimg` lists all six flags.

## (c) What `init` does

1. Sources `/etc/rescue.conf`; mounts proc, sysfs, devtmpfs, devpts, `/run`, `/tmp`, configfs, pstore; hostname `p3s-rescue`; mirrors kmsg to `/dev/pmsg0` (ramoops).
2. **USB gadget** (`p3s-gadget.sh`): configfs gadget `p3s`, 18d1:4ee2, ACM (console on ttyGS0) + NCM + RNDIS on the single UDC; falls back to ACM only. Status 0 ok, 2 no UDC, 3 bind failed, 1 other.
3. **Addresses** (status 0): NCM phone 198.51.100.2/24 (host 198.51.100.1), RNDIS phone 203.0.113.1/24 (host 203.0.113.2). No DHCP server is started.
4. **SSH**: dropbear on both addresses, port 22, pubkey only, only if an `authorized_keys` exists. Host key is generated each boot (the rootfs is RAM). Users `root` and `rescue`.
5. **Boot menu** (5 s): default/timeout/vol-up = rootfs; vol-down or `rescue` = stay; `telnet` = debug telnet. Then spawns shells on console and ttyGS0.
6. **UFS gate (host-role boot bug)**: at v103, `load_ufs_modules` and `p3s-blockmap` run only if `GADGET_STATUS=0`. In USB host role there is no UDC (status 2), so UFS never probes, `p3s-root` is not found and the phone stays in rescue with no USB.
7. PCIe/Wi-Fi and GPU bring-up are opt-in (`RESCUE_PCIE_AUTO=0`, `RESCUE_GPU_AUTO=0`).
8. **Root filesystem** (`try_switch_root`, 20 s): `p3s-find-userdata` needs exactly one partition with GPT `PARTNAME=userdata` and a PARTUUID. It reads the ext4 label (offset 1144) and requires `p3s-root` (ext4 directly on userdata). Runs `e2fsck -p` (`-fyD` on rc 4-7), mounts ext4.
9. **Expects of the rootfs**: any of `lib/systemd/systemd`, `usr/lib/systemd/systemd` (executable), `sbin/init` (file or symlink), `bin/sh`. It then always executes **`/sbin/init`** via `switch_root -c /dev/console`, after moving dev/proc/sys/run.
10. **Sync into rootfs** before switching (overwrites each boot): `usr/sbin/p3s-{gadget-init,pcie-init,touch-probe,touch-selftest,touch-accept,wlan-accept,wlan-try,gpu-init,gpu-accept}`, `usr/lib/p3s-{pcie,gpu}.sh`, `etc/systemd/network/10-gadget.link`, BCM4389 firmware to `lib/firmware/brcm{,-p3s}`, and `lib/modules/<uname -r>` (deleted, then copied; `/lib` symlink handled). It does **not** sync `p3s-gadget.sh`, the UFS `p3s/` modules, or any systemd unit.
11. Kills rescue dropbear/shells. On failure to find a rootfs, stays in a PID 1 supervision loop; `p3s-go-rootfs` retries.

**The rootfs must therefore supply** (upstream `build-rootfs.sh`, Debian + systemd): `p3s-gadget.service` (runs `p3s-gadget-init` before sshd; re-adds the IPs); `/usr/lib/p3s-gadget.sh` only as a fallback (`p3s-gadget-init` sources it when no configfs gadget exists; `build-rootfs.sh` 1300-1306 installs it); `serial-getty@ttyGS0`; sshd and a key; fstab `LABEL=p3s-root / ext4 errors=remount-ro,noatime 0 0`; USB netdevs unmanaged by the network manager; udev rule `SUBSYSTEM=="block", ENV{PARTNAME}=="?*", SYMLINK+="block/by-name/$env{PARTNAME}"`; touch power rule (`s6sy761`, `power/control=on`); sleep targets masked; optional `p3s-gpu-init.service` and `p3s-pcie-wlan.service`. It also adds `p3s-decon-unmask` (writes the DECON register through `/dev/mem`), `p3s-fb-unblank`, `p3s-dpms-bl-sync`; **inferred** to matter for display updates/blanking under niri: check before Slice C.
For Arch (**inferred**): usrmerge is compatible (`/sbin/init` resolves to systemd; `usr/sbin` symlink works).

### Firmware

| In rootfs/initramfs (`/lib/firmware/brcm/`) | Stock source file | README sha256 prefix |
|---|---|---|
| `brcmfmac4389-pcie.bin` | `bcmdhd_sta.bin_c0` | `7ddb80fc` |
| `brcmfmac4389-pcie.clm_blob` | `bcmdhd_clm.blob` | `d52bc311` |
| `brcmfmac4389-pcie.txt` | `nvram.txt_ES32_semco_c0` | `e8f03991` |
| `BCM.samsung,p3s.hcd` (BT, optional) | e.g. `bcm4389C1_semco.hcd`, cut to start at `BRCMcfgS` `0x00250000` (11-byte header removed) | none |

Fallbacks in `/lib/firmware/brcm-p3s/` keep stock names (`bcmdhd_sta.bin_c1`, `bcmdhd_sta.bin`, `bcmdhd_clm.blob`, `nvram.txt*`), selected by `p3s-pcie-init --select-fw`. Source is stock `vendor.img` from `super.img` (their unit: `G998BXXSJHZC2`). **The directory inside vendor is undetermined** (a grep of `p3s-rescue/` and `docs/` finds only their extraction folder `stock/wifi-vendor/`). Which stepping the owner's phone needs (C0/C1, SEMCO/Murata) is **undetermined**; their docs report a C1 module with BT patch `BCM4389C1 SEMCO E53 ES40`.

### The fix, commit `b35408fd249af2ee0686bfe71e776ba83bc30d31` (#255)

It also edits `scripts/verify.sh` (not needed). v103's `initramfs/` is identical to the commit's parent, the saved patch applies cleanly and yields blob `c4366ed98eaaba8f4ee8af170dff2d99bb36d93e` (checked on a scratch copy).

```diff
-if [ "${GADGET_STATUS}" = "0" ]; then
-    load_ufs_modules || true
-    if [ -x /usr/sbin/p3s-blockmap ] && [ -d /sys/class/block/sda ]; then
-        p3s-blockmap >/dev/kmsg 2>&1 || true
-        [ -e /dev/block/by-name/boot ] && BLOCKMAP_MAPPED=1
-    fi
+if [ "${GADGET_STATUS}" != "0" ]; then
+    log "gadget unavailable (stage=${GADGET_STATUS}); loading UFS modules anyway so rootfs can boot"
+fi
+load_ufs_modules || true
+if [ -x /usr/sbin/p3s-blockmap ] && [ -d /sys/class/block/sda ]; then
+    p3s-blockmap >/dev/kmsg 2>&1 || true
+    [ -e /dev/block/by-name/boot ] && BLOCKMAP_MAPPED=1
 fi
```

## (d) Steps needing root or touching the host outside the build tree

| Script | Root | Outside the build tree |
|---|---|---|
| `build.sh` | none | reads inputs from `/home/<user>/...`; writes `/tmp/p3s-out` by default; prepends `/sbin:/usr/sbin` to PATH |
| `package-bootimg.sh` | none | reads stock boot and writes hand-off under `/home/{gregor,user}/phone-second-life-data/mb011/` |
| `build-rootfs.sh` | **`sudo -n` required** (checked at line 66): loop mount (116) and umount (101-108, 1621); `rm -rf` of mount/stage dir (108, 1616); mmdebstrap (150); root writes of every config/file into the image (163-1595); chroot: useradd/passwd (201-205), ssh-keygen (227-230), dpkg (264), apt (301-303), systemctl (486, 542, 1597), dconf (530), glib-compile-schemas (1276), update-alternatives (1419); mounts proc/sysfs/`/dev` (297-300); `dropbearkey` via `qemu-aarch64` (1557); root `mkfs.ext4 -d` and chown (1614-1615) | mount dir in `/tmp`; reads `~/.ssh/authorized_keys` or `id_ed25519.pub`; copies host `/etc/resolv.conf` into the image; searches `/var/tmp/p3s`, `/tmp/p3s-*` for a dropbear binary; needs binfmt/qemu |
| Host side of USB | root to set 198.51.100.1/24 or install the udev rule `/etc/udev/rules.d/90-omnipha-usb-net.rules` | only when the phone is connected |
| This recipe | none | downloads into `toolchains/dl` |

For Slice C the rootfs needs the same ownership work without root: `mke2fs -d` under `fakeroot` (present) is the **inferred** route; running ARM programs in a chroot is not needed if packages are installed on the phone.

## Verification done

- All tree paths used by the recipe exist in `src/wt-v103`; `gen_init_cpio` exists in `build/v103/usr/`.
- The 12 apk URLs, dropbear, busybox and toolchain URLs answer HTTP (200, or redirect for Arm).
- Patch application and resulting blob hash checked. The recipe itself was **not run**.
- Slice A outputs (produced by A, seen 2026-12-23 02:18, not checked by us): `arch/arm64/boot/Image` (14,909,952 bytes) and the four UFS `.ko` files.
- Recipe `sh` blocks pass `bash -n`. `build/v103/usr/gen_init_cpio -h` (host tool built by slice A) was run for its usage text.
- Read only in part: `build-rootfs.sh`, `p3s-pcie.sh`, `p3s-gpu.sh`; several `initramfs/usr/sbin` helpers (flash-boot, pcie-init, touch-*, ufs-stress, reboot-recovery) not read.
