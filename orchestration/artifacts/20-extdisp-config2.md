# 20. `extdisp` images rebuilt with the missing config options

No phone contact. **Nothing here has been booted.** Kernel source unchanged: `src/wt-extdisp` at `3de0e3647f3454e666d0b50cfb389d35e625db4e` on the laptop and on <build-host> (clean). Nothing committed or pushed.

## Requested options (read from the `-cfg` trial; `diffconfig` against the final `.config` shows only `INITRAMFS_*`, and the two final ones differ only in the DTB name)
| Group | Options | Result |
|---|---|---|
| Crypto/iwd | `CRYPTO_USER_API_{HASH,SKCIPHER,AEAD,RNG}`, `KEY_DH_OPERATIONS`, `PKCS8_PRIVATE_KEY_PARSER`, `ASYMMETRIC_KEY_TYPE`, `ASYMMETRIC_PUBLIC_KEY_SUBTYPE`, `X509_CERTIFICATE_PARSER`, `PKCS7_MESSAGE_PARSER`, `CRYPTO_{CMAC,MD4,MD5,DES,ECB,CBC,HMAC,SHA1,SHA256,SHA512,AES,RSA,DH,ECDH}` | all `=y` |
| Sandbox/systemd | `SECURITY`, `SECURITY_LANDLOCK`, `EXT4_FS_SECURITY`, `SECCOMP`, `SECCOMP_FILTER`, `USER_NS`, `BPF_SYSCALL`, `CGROUP_BPF` | all `=y`. `CONFIG_LSM="landlock,lockdown,yama,loadpin,safesetid,ipe,bpf"` (default; landlock is first, the others are not built) |
| Desktop/input | `INPUT_UINPUT`, `HID_MULTITOUCH`, `HID_GENERIC`, `USB_HID`, `INPUT_EVDEV`, `BLK_DEV_LOOP`, `FUSE_FS`, `OVERLAY_FS`, `BINFMT_MISC`, `CRYPTO_LZ4`, `ZRAM_BACKEND_LZ4` | all `=y` |
| | `ZRAM`, `TUN` | `=m` |
| | `ZSMALLOC` | **`=m`, not `=y`**: it has no prompt in `mm/Kconfig`, so it only follows the `select` from `ZRAM=m`. `modprobe zram` pulls it in |
| Unchanged | `DRM_FBDEV_EMULATION=y`, `SND_USB_AUDIO=y`, `HOTPLUG_CPU=y` | |
| CPU idle | `CPU_IDLE`, `ARM_PSCI_CPUIDLE` (plus `ARM_PSCI_CPUIDLE_DOMAIN`, `DT_IDLE_STATES`) | `=y` |
| | `ARM_CPUIDLE` | not available: `depends on ARM` (32-bit) |

Already `=y` before this build: `ASYMMETRIC_KEY_TYPE`, `ASYMMETRIC_PUBLIC_KEY_SUBTYPE`, `X509_CERTIFICATE_PARSER`, `PKCS7_MESSAGE_PARSER`, `CRYPTO_SHA256`, `CRYPTO_RSA`, `CRYPTO_ECDH`, `SECCOMP`, `SECCOMP_FILTER`, `USER_NS`, `INPUT_UINPUT`, `HID_MULTITOUCH`, `HID_GENERIC`, `USB_HID`, `INPUT_EVDEV`, `BLK_DEV_LOOP`. An on-device failure attributed to one of these has another cause.

zram has only the lz4 backend (now its default); lzo/lzo-rle and zstd are not built, so tools asking for them will fail.

## CPU idle: it will not do anything yet
- No `idle-states`, `cpu-idle-states` or `arm,psci-suspend-param` in any `exynos2100*` DT file. The CPUs have `enable-method = "psci"` only. Both built DTBs also have 0 matches for `idle-state|suspend-param`.
- By reading `cpuidle-psci.c` (not run): with no DT states the driver returns `-ENODEV` and does not register, so the CPUs keep using plain WFI as before. **Do not expect the 70 to 80 C idle temperature to drop because of this config.** cpufreq (the module) is the available lever; idle states would need real suspend parameters from a trusted source.
- The tick is periodic (`HZ_PERIODIC=y`, `NO_HZ_IDLE` off, `HZ=250`), so idle CPUs are woken 250 times a second. This may add to the idle temperature (not measured, not changed).

## CPU hotplug panic (recorded, nothing changed)
- `HOTPLUG_CPU=y`. Offlining a CPU uses PSCI `CPU_OFF` (`cpu_psci_cpu_die` in `arch/arm64/kernel/psci.c`).
- `cpu_die()` in `arch/arm64/kernel/smp.c` calls it and then `BUG()`. If the firmware returns from `CPU_OFF`, that `BUG()` runs in the idle task, which matches "Attempted to kill the idle task!". This is an inference from the source, not a trace.
- `CONFIG_SUSPEND=y`: suspend-to-RAM offlines the secondary CPUs the same way. **Keep systemd suspend/sleep masked** until this is understood.
- PSCI `CPU_SUSPEND` on this firmware is untested; no idle states means it is not called by cpuidle.

## Modules (21; one tarball for both images)
`exynos2100-acpm-cpufreq`, `zram`, `zsmalloc`, `tun` (the last three are new), `arm_smccc_trng`, `exynos-trng`, `rng-core`, `udl`, `brcmfmac`, `brcmfmac-bca`, `brcmfmac-cyw`, `brcmfmac-wcc`, `brcmutil`, `phy-exynos-ufs`, `ufshcd-core`, `ufs-exynos`, `ufshcd-pltfrm`, `efivarfs`, `ip_tunnel`, `tunnel4`, `sit`.

CPU frequency driver: `modprobe exynos2100-acpm-cpufreq`. `modules.dep` lists no dependencies for it; as in artifact 15, nothing autoloads it.

**Install the new tarball together with the image.** The release string is the same as before (`7.3.0-p3s-rescue+`), but `SECURITY`, `BPF_SYSCALL` etc. change kernel structures, so old `.ko` files may load and misbehave.

## Build and checks
- <build-host> `build/v103-extdisp-rescue/` and `-hs/`, fresh directories, same `build.sh` for both, now with the extra `scripts/config` line and a wider `cfg()` check after both `olddefconfig` passes. Previous builds kept as `*-prev2`; `-cfg` is the scratch config trial.
- Both: `MAKE_EXIT=0`, 0 lines matching `warning`, `KO_UNCHANGED`, `EMBED_OK`. The two `.config`s differ only in `BUILTIN_DTB_NAME`. Each `Image` contains its own DTB and not the other.
- All 21 modules: vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`; the stripped module trees of the two builds are identical.
- Packed on the laptop as in artifacts 11/14. `unpack_bootimg` payloads `cmp` equal; `info_image` algorithm NONE; `verify_image` passes (copy named `boot.img`); `sha256sum -c` OK.
- `Image` 21611008 bytes (previous build 20009472, so +1601536); unpadded boot image 26046464; final size 67108864 each.

## Outputs (`out/`, `SHA256SUMS` updated)
- `boot-v103-extdisp.img` `a9189c42bcb0e667b75e9ca9022d01fa7fd1c489a59a07b5591ae5b0e289950f`
- `boot-v103-extdisp-hs.img` `08b0371e35cc81d4070962bb760f07da6c9c21fc3c418d21df3929a973b807e9`
- `modules-v103-extdisp.tar.xz` `1c803a072129592775ca22db1e31a772b2ad4879ce3f5eb5737a195b903e3066`

The previous images in `out/` were overwritten (their <build-host> build inputs remain in `*-prev2`).

## Not covered
These options exist only in the <build-host> `build.sh`. `p3s_rescue_defconfig` and the laptop's `build/v103-extdisp/.config` do not have them, so a build from either would lose them.
