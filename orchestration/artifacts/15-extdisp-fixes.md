# 15. Fixes for review 13 (`extdisp`), rebuilt images

No phone contact. **Nothing here has been booted.** Nothing pushed. All suggested fixes were applied; none looked wrong on reading the code.

## Findings
| ID | Commit | Fix | Proof |
|---|---|---|---|
| B1 | `c0a6e55dd` | `gpu-thermal` `polling-delay` 0 to 1000 ms; passive stays 250. No critical trip (review: only after logs show sane sensor-3 values). **That half stays open.** | Both DTBs: `polling-delay = <0x3e8>`, passive `<0xfa>`. |
| S1 | `df4941022` | `gs101_phy_exit` clears `pipe3_ready` under `phy_mutex` before isolating, PIPE3 instance only. | Compiles. PMA isolation (PMU 0x730) is separate from UTMI (0x72c), and `dwc3_phy_exit` exits usb3 before usb2. |
| S4 | `966605301` | `/delete-node/` of isp-, npu-, cp-thermal in p3s. | Both DTBs: none of the three (nor g3d) present. |
| S2 | `1b462d658` | New `exynos2100-p3s-hs.dts` (includes the main one; `phys = <&usbdrd_phy 0>`, `usb2-phy`, `high-speed`), in the dts Makefile. | See DTBs below. |
| S3 | `3de0e3647` | `p3s_rescue_defconfig`: cpufreq `=m` (plus `CPU_FREQ`, schedutil, `CPU_THERMAL`). The images are built from `build/v103-extdisp/.config`, not the defconfig, so the <build-host> `build.sh` also runs `scripts/config --module` on its copy. | `.config` has `=m` after both `olddefconfig` passes. The defconfig itself was not built. |

## Cooling devices with cpufreq absent at boot
Read in `thermal_core.c`, `thermal_of.c`, `cpufreq.c`; not run.
- The CPU cooling devices are created by the cpufreq core when a policy comes online (`CPUFREQ_IS_COOLING_DEV`), so until the module loads they do not exist. Zones register and poll as usual, the CPU passive trips throttle nothing, and the 110 C critical trips still work. The boot clocks stay as the bootloader left them.
- On load, `thermal_cooling_device_init_complete` binds each new cooling device to the zones whose `cooling-maps` name it. On `rmmod` they are unregistered; the last requested frequency stays programmed.
- GPU: the cooling device appears only when panfrost registers devfreq cooling, so `gpu-thermal` throttles nothing before that.
- Nothing autoloads the module: `modinfo` shows no alias, and `/init` only `insmod`s the four UFS modules. `/init` does copy the module tree into the rootfs.
- Load by hand, after checking the zones read sane values:
  `insmod /lib/modules/7.3.0-p3s-rescue+/kernel/drivers/cpufreq/exynos2100-acpm-cpufreq.ko`

## Built-in DTB selection and build
`CONFIG_BUILTIN_DTB_NAME` (string, `arch/arm64/Kconfig`) is written to the DTB list by `scripts/Makefile.vmlinux` and linked into the Image. `BUILTIN_DTB_FORCE=y`, so the bootloader's DTB is ignored. Hence two kernel builds:
- <build-host> `build/v103-extdisp-rescue/` (SuperSpeed) and `build/v103-extdisp-rescue-hs/` (`build.sh -hs exynos2100-p3s-hs`).
- The previous directory was renamed to `v103-extdisp-rescue-prev` (can be deleted).
- Both: `MAKE_EXIT=0`, fresh directories, 0 lines matching `warning` in `build.log`, `KREL=7.3.0-p3s-rescue+`, GCC, `src/wt-extdisp` at `3de0e3647`.
- The 18 stripped modules and `initramfs.cpio.gz` are identical in the two builds, so one modules tarball serves both. The count rose from 17 by the cpufreq module. Initramfs inputs and packing are as in artifacts 14 and 11.

## DTB check
Each built DTB was byte-matched inside its own Image (the other DTB is absent from it), then decompiled with `dtc`.

| Image | DTB sha256 | `phys` / `phy-names` | `maximum-speed` | gpu polling |
|---|---|---|---|---|
| SuperSpeed | `534a1d6a...1124` | two, `usb2-phy`, `usb3-phy` | `super-speed` | 1000 / 250 ms |
| HS | `d57980c2...8361` | one, `usb2-phy` | `high-speed` | 1000 / 250 ms |

## Outputs (`out/`)
Both images are 67108864 bytes (unpadded 24387584). `unpack_bootimg` payloads `cmp` equal; `info_image` shows algorithm NONE; `verify_image` passes on a copy named `boot.img`; `sha256sum -c` is OK for all three.
- `boot-v103-extdisp.img` `87557729fdbeca495ecdc404bd165dc03b8ca3d6cca4199a0651276b3bad6a4c`
- `boot-v103-extdisp-hs.img` `12f5d1f1f09dc1ad69f866cd8312d38841eca9642cd915d35c78638b4a5681d2`
- `modules-v103-extdisp.tar.xz` `62c6b80b8b377ac645668fe5dee5483f4eccb2bf52446234fbd0bd078991a4a0`

## Untested / still open
- Nothing booted: USB (either speed), DP alt-mode, thermal readings, cpufreq load, the S1 path.
- GPU critical trip (second half of B1).
- The HS image keeps the 0001 driver changes (DP alt-mode in `max77705_typec.c`); only the device tree returns to v103's USB path.
- The review's other suggestion under S2 (a console that does not depend on USB) and its notes N1 to N7 were not acted on; USBDP supplies are still unspecified.
- Artifact 14's hashes and build details are superseded by this file.

## Additional checks on the shipped files
- Kernel unpacked from each `out/` image: SuperSpeed `b2c1f3a1521921e02f01698e27088c22f399c0b0d47a917fbbe4a12ece9ed4cb`, HS `23497dae3304b40c28e91291bbcc6bb20585a38a39aef475182b46358c14955b`; both match their <build-host> `Image`. Initramfs `527ed3384ad2332c0a4b765d8a9ceb39b3166d6a4169f440485b32bb374dd666`.
- `.config` differences: previous build to new SuperSpeed build, only cpufreq `=y` to `=m`; SuperSpeed to HS, only `BUILTIN_DTB_NAME`.
- `make p3s_rescue_defconfig` into a scratch directory gives cpufreq `=m` with `CPU_FREQ`, schedutil default, `CPU_THERMAL`, `CPU_FREQ_THERMAL` `=y`. Not compiled from that config.
- The two decompiled DTBs differ only in `phys`, `phy-names` and `maximum-speed`. `gpu-thermal` has trips 85/95 passive and 115 hot, no critical.
- The `modprobe` uses in the initramfs scripts (PCIe, Wi-Fi) do not name cpufreq.
- For shipped images the S3 setting comes from the <build-host> `build.sh`; the laptop's `build/v103-extdisp/.config` still says `=y`, so a build from it elsewhere would be built in again.
- Follow-up: check `tests/extdisplay/` for any assumption that cpufreq is present at boot (not looked at).
