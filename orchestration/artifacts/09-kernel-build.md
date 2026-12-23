# 09 - Kernel build at v103 (slice A)

## Result
`make Image dtbs modules` finished with `MAKE_EXIT=0` using LLVM. The GCC fallback was not needed and no toolchain was downloaded (`toolchains/` was not created).

**Slice C must note:** this Image has `CONFIG_INITRAMFS_FORCE=y` and an empty `CONFIG_INITRAMFS_SOURCE`, so it ignores any initramfs passed by the bootloader (that is, a boot.img ramdisk) and has no rescue userspace built in. `p3s-rescue/scripts/build.sh:584-592` sets `INITRAMFS_SOURCE=initramfs.cpio.gz` and rebuilds `Image` in a second pass. That pass has not been run here. This Image proves the kernel compiles; it is not yet the one to flash.

## Source and compiler
| Item | Value |
|---|---|
| Worktree | `src/wt-v103`, HEAD `4e96a5b7b1aa420a649e68da7472698141fc5875`, `git status --porcelain --ignored` empty after the build |
| Output | `build/v103/`, log `build/v103/build.log` |
| Compiler | clang 23.1.7, LLD 23.1.7 (`include/generated/compile.h`) |
| Defconfig | `p3s_rescue_defconfig` (the other p3s entry is the fragment `p3s_audio_speaker.config`, not applied) |
| Kernel release | `7.3.0-p3s-rescue+` (modules must be installed under this name) |
| Command | `make -C src/wt-v103 O=<root>/build/v103 ARCH=arm64 LLVM=1 -j14 Image dtbs modules` |

Host build machinery (`Makefile Kbuild Kconfig scripts tools usr`) has no diff between the reviewed HEAD `c3f0fc2bf` and v103 (`git diff --stat` empty).

## Warnings
1 compiler warning (`grep -cE 'warning:' build.log`): `-Wcomment`, `'/*' within block comment`, line 91 of `exynos2100-p3s.dts`, reported at log line 98 among the DTC steps. No `WARNING: modpost` lines and no dtc `Warning (...)` lines matched.

## Outputs
| File | Size (bytes) | sha256 |
|---|---:|---|
| `build/v103/arch/arm64/boot/Image` | 14909952 | `614668faeecdb018fd27add228bf2fc64eda447812b74f4fb730a7be3fcf65e5` |
| `build/v103/arch/arm64/boot/dts/exynos/exynos2100-p3s.dtb` | 35856 | `a1e482b1ba700e4784acba496eba2d8f403ce3746ff4c97acf573e999da94445` |

`file` on the Image: `Linux kernel ARM64 boot executable Image, little-endian, 4K pages`.

## Boot configuration
- `CONFIG_BUILTIN_DTB=y`, `CONFIG_BUILTIN_DTB_NAME="exynos/exynos2100-p3s"`, `CONFIG_BUILTIN_DTB_COMPAT="samsung,p3s"`, `CONFIG_BUILTIN_DTB_FORCE=y`
- `CONFIG_CMDLINE_FORCE=y`, `CONFIG_INITRAMFS_FORCE=y`
- `CONFIG_CMDLINE="console=ttyGS0 loglevel=8 ignore_loglevel panic=10 panic_on_oops=1 fbcon=font:TER16x32 console=tty0 printk.devkmsg=on ramoops.mem_address=0x8f000000 ramoops.mem_size=0x40000 ramoops.record_size=0x20000 ramoops.pmsg_size=0x20000"`

## Modules (16 `.ko`)
| Driver | Config | State |
|---|---|---|
| ufs-exynos | `CONFIG_SCSI_UFS_EXYNOS=m` | module `drivers/ufs/host/ufs-exynos.ko` |
| panfrost | `CONFIG_DRM_PANFROST=y` | built-in (`modules.builtin`) |
| brcmfmac | `CONFIG_BRCMFMAC=m` | module, plus `-wcc`, `-cyw`, `-bca` and `brcmutil` |

Also modules: `ufshcd-core`, `ufshcd-pltfrm`, `phy-exynos-ufs`, `exynos-trng`, `arm_smccc_trng`, `rng-core`, `efivarfs`, `ip_tunnel`, `tunnel4`, `sit`.

## Config symbols (`build/v103/.config`)
| Symbol | Value |
|---|---|
| DRM_SIMPLEDRM | y |
| DRM_PANFROST | y |
| DRM_UDL | not set |
| USB_XHCI_HCD | y |
| TYPEC | y |
| TYPEC_DP_ALTMODE | not set |
| USB_DWC3 | y |
| PHY_EXYNOS5_USBDRD | y |
| CPU_FREQ | not set |
| DRM_DISPLAY_DP_HELPER | absent (hidden bool, no enabled option selects it) |
| BLK_DEV_LOOP | not set |
| EXT4_FS | y |
| F2FS_FS | not set |
| CGROUPS | y |
| NAMESPACES | y |
| FHANDLE | y |
| AUTOFS_FS | y |
| TMPFS_POSIX_ACL | y |
| INPUT_UINPUT | y |
| HID_MULTITOUCH | not set |

The six systemd symbols asked for (CGROUPS through TMPFS_POSIX_ACL) are all `y`. Gaps against the goals: no `DRM_UDL` or `TYPEC_DP_ALTMODE` (external display, slice D), no `CPU_FREQ` (slice D patch 0002), no `BLK_DEV_LOOP`, `F2FS_FS` or `HID_MULTITOUCH`.
