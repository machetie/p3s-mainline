# 73. `merged7`: integration build, images `merged7a` and `merged7b`

2026-12-23. **Built and packed only. The phone was not contacted; nothing was flashed or booted.** Plan: `plans/merged7.md`,
plus the later orchestrator update (suspend 0007, `p3s_dpkms-pm.ko`).

## Outputs (all in `out/SHA256SUMS`; `sha256sum -c` passes)
| File under `out/` | sha256 |
|---|---|
| `boot-v103-merged7a-hs.img` | `505cd4983e34d8f64e0770b8b491469ff926def69fb979f2d61c538cf0575307` |
| `boot-v103-merged7b-hs.img` | `be89c061d0ef4c611abe8cef7a7ec0e76ff30b9b025da453fcbd69bace207149` |
| `modules-v103-merged7a.tar.xz` (24 = merged7m's 23 + `exynos2100-acpm-mif.ko`) | `aef9e1f56e1dc7fc03c92bf456b4f9f0057122b33c51435bf6abcaa51b164a80` |
| `modules-v103-merged7b.tar.xz` (24) | `ccd2964a272f34ec76363c23b27a96ed648607b07b9d6c5103a18df694f2cbc4` |

`extmods-merged7a/` and `extmods-merged7b/` hold byte-identical files:

| Module | sha256 |
|---|---|
| `p3s_dp.ko` | `fc481e2162b8e7523878d940b2ee5a690f83412080292a909cdeb62d943d7d5c` |
| `p3s_dpkms.ko` | `9c8d2e5cddfd33910406ea256d1de3502e23305c2b48d72b1ea4e988820403e5` |
| `p3s_dpkms-pm.ko` (with `p3s_dpkms-pm.diff`; module name is still `p3s_dpkms`) | `999d1b44000faf17a6c0717cd1dde8f8c040a991000a90403ff62c0c3581e9f6` |
| `p3s_dpaudio.ko` | `177981774302be42fa76e90d2b641c74d30d6d5b6858ef0d85a881cd2872b724` |
| `cs40l25.ko` | `2faac36e77d2209b46cffeb59a9014881dfcb9853bc4528782d9ea9875f5e703` |
| `exynos2100-acpm-mif.ko` (copy of the in-tree build) | `edc48667cad4a656c92b61b94177f428526842b621461a2844a31fbbc2c535a0` |
| `p3s_clkpeek.ko` (rebuilt from <build-host> `mif/peek`) | `e467b4b706115534f40a652524771817c26a408e86bd9da21cc92bc3f96598be` |

## Source
Branch `merged7` from `315de71f5`, worktree `src/wt-merged7` (laptop and <build-host>, same hashes, moved by git bundle).
7a = `689dd2807`, 7b = `67b3aa22f` (each build log records `HEAD=`).

| Commit | Content | DTB `W=1` warnings (base: 4) |
|---|---|---|
| `bc74aca70` | thermal tiers (applied as is) | 4 |
| `4a3699863` | `p3s_bt_firmware.config` (from bluetooth 0003; 0001/0002 not applied) | 4 |
| `5b1c1a6c7` | MIF devfreq driver | 4 |
| `aa765de96` | haptics DT, **ported**: `patches/merged7-ports/haptics-0001-on-merged7.patch` (only the end-of-DTS context differed) | 4 |
| `75783831a` `c8c6b435d` `bd8bab962` `54a01747e` `ac3087d79` `e8f2921c5` | suspend 0002..0007 (0001 skipped, already in base; README marks none unready) | 4 each |
| `689dd2807` | `p3s_wakeup_debug.config` | 4 |
| `67b3aa22f` | PDMA0 / dp-audio node, **ported** the same way: `patches/merged7-ports/dp-audio-0001-on-merged7.patch` | 4 |

Suspend patch files used (sha256 prefixes): 0002 `3d2eb800a79b`, 0003 `db09a5114b4a`, 0004 `eb78cafa64a5`,
0005 `beb60b67b56d`, 0006 `40579fc35591`, 0007 `8f3ff50b3c46`, `p3s_dpkms-pm.diff` `4f41a98381e5`, README `95f538b4a77e`.

Outside git: BT blob `firmware-stock/.../BCM.samsung,p3s.hcd` (sha256 `1796349c...67bcb`, the trimmed file of artifact 17)
copied to <build-host> `firmware-private/brcm/`; `dp/` live sources snapshotted to <build-host> `dp-merged7/`; `drivers-oot/cs40l25`.
Build scripts: <build-host> `build/v103-merged7{a,b}-hs/build-merged.sh` (merged7m's plus the three fragments, MIF `=m`,
`M7_CONFIG_OK`) and `merged7-scripts/`.

## Checks
| Check | Result |
|---|---|
| Both builds | rc 0; `BUILD_OK EMBED_OK KO_UNCHANGED`, all config checks incl. `MODEM_CONFIG_OK`, `M7_CONFIG_OK`; kernel warnings 0 |
| External modules, `W=1` | 0 warnings for all six builds, each image |
| vermagic (31 = 7 external + 24 in tree, per image) | all `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` |
| `-hs` DTB | passive trips 12 (merged7m: 5); `haptics@40` under `i2c@10550000`; 7a has no `pl330`/`dp-audio`; 7b has `dp-audio@1a510000` with `dma-controller@1a510000` |
| Trace events | `__tracepoint_ipi_raise`, `ipi_entry`, `timer_start`, `hrtimer_start` in `System.map` |
| BT blob | found byte for byte in both `Image` files |
| Packing | header v3, os 11.0.0 / 2026-01, same cmdline as merged7m; `avbtool verify_image` as `boot.img` pass, NONE; 67108864 bytes; kernel and ramdisk `cmp` equal |

| Suspend series | `git range-diff` against <build-host> branch `suspend`: all six commits `=`; the only regulator-file difference from that branch is the modem's `buck7s` |
| Built-in DTB | each image's `-hs.dtb` occurs byte for byte in its own `Image` |
| Base worktrees | `wt-merged6` diff sha256 `05898105...e655e` on laptop and <build-host>; `wt-merged7-modem` clean at `315de71f5` on <build-host> |

Not run: `checkpatch`, `dtbs_check`, host tests (no modem file changed).

## Config
7a and 7b `.config` are identical. Against merged7m: `EXPERT=y` (for `DPM_WATCHDOG`), `EXTRA_FIRMWARE`,
`EXTRA_FIRMWARE_DIR`, `FTRACE`, `FUNCTION_TRACER` (with `DYNAMIC_FTRACE`, `FUNCTION_GRAPH_TRACER`, `TRACEPOINTS`,
`FUNCTION_ALIGNMENT` 4 -> 8), `PM_DEBUG`, `PM_ADVANCED_DEBUG`, `DPM_WATCHDOG` (60 s), `ARM_EXYNOS2100_ACPM_MIF_DEVFREQ=m`,
and newly visible symbols left off. `IRQSOFF_TRACER` is off.
Dropped from plan step 6, not Kconfig symbols in this tree: `CONFIG_TIMER_STATS` (use `timer:*` events) and `CONFIG_IPI`
(use `ipi:*`). `TRACEPOINTS` comes in by selection; `CPU_IDLE` was already on.

## Display modules versus merged6
- `p3s_dp.ko` differs: `p3s_dp.c` (233 diff lines) and `p3s_dp.h` (31) changed (audio hooks), and the config differs.
- `p3s_dpkms.ko` differs: its own sources equal `dp-merged6/`, but `backend_decon2.c` includes the changed `p3s_dp.h`,
  and it is built against the ftrace config.
- `p3s_dpkms.ko` and `p3s_dpkms-pm.ko` share a module name: install only one of them.

Snapshot built from (<build-host> `dp-merged7/`, sha256): `p3s_dp.c 0265e722...`, `p3s_dp.h 253b34ba...`,
`p3s_dpaudio.c d3fa646e...`, `backend_decon2.c eecd4631...`, `drv.c ebd170c6...`, `p3s_dpkms.h 5ded344d...`.

## Boot-risk list: new at boot without any module load
Relative to merged6; the modem items are those of merged7m (artifact 66).
1. **Suspend 0002/0007**: PMIC IRQ domain, RTC alarm, reworked power key, changes in the regulator driver that also does
   power-off. Check power key and power-off on first boot.
2. **Suspend 0004/0005/0006**: PSCI `SYSTEM_SUSPEND` not registered, PMU suspend/CPU-offline blockers, touch resume.
3. **Haptics DT**: `usi_0` sets its mode in SYSREG, `i2c@10550000` probes, pins `gpp0-0/1` muxed. Address 0x40 gets no
   driver unless `cs40l25` is loaded.
4. **Bluetooth**: `hci_bcm` now finds the patchram and downloads it to the controller at boot (first time).
5. **Thermal retune** (70/80/90 C tiers, faster passive polling).
6. **Debug options**: ftrace (patched out until used), `DPM_WATCHDOG` panics after a 60 s stuck suspend/resume callback.
7. **Modem**: `exynos-cpboot` autoloads (inert probe), new `vddrf` regulator and `cp_mailbox` node.
8. **Image size**: `Image` is 25739776 bytes against merged7m's 21748224 (about 4 MB more). Boot with this size is untried.
9. **7b only**: the `p3s,dp-audio` device and a fixed clock are created; PDMA0 is not touched until the module loads.

**Autoload traps.** `modinfo` aliases: `cs40l25.ko` matches the haptics node, `p3s_dpaudio.ko` matches `p3s,dp-audio` (7b).
Installed under `/usr/lib/modules` and `depmod`ed, udev loads them at boot; `p3s_dpaudio` would also pull in `p3s_dp` and
touch PDMA0. Keep both outside the module tree and `insmod` them by path, or blacklist them. `exynos2100-acpm-mif` has no
alias (it is in the modules tarball and initramfs, never auto-loaded).

## Install and rollback (lead; not run)
**Old and new modules do not mix.** vermagic is unchanged, but `.gnu.linkonce.this_module` is 0x2c0 bytes in merged7m
and 0x480 in merged7a (measured with `readelf` on `s3c2410_wdt.ko`), so the loader refuses modules of the other build.
Always switch image, module tree and external `.ko` together.

Rollback set, on laptop and phone first: the image and modules the phone runs now (merged6 or merged7m; check). If it still runs merged5
or older, first do artifact 61 install step 1 (userspace `Unknown-1` to `DSI-1` edits). Artifact 66's optional
`blacklist exynos-cpboot` keeps the modem driver unprobed on the first boot.
1. Verify sha256 on the phone; `dd if=/dev/disk/by-partlabel/boot of=/root/boot-before-merged7.img bs=4M`.
2. `cp -a /usr/lib/modules/7.3.0-p3s-rescue+ /root/modules-before-merged7`; save the installed `p3s_*.ko`.
3. `tar -C /usr -xf modules-v103-merged7a.tar.xz`; replace `p3s_dp.ko` and `p3s_dpkms.ko` in their usual place;
   `printf 'blacklist cs40l25\nblacklist p3s_dpaudio\n' > /etc/modprobe.d/p3s-merged7.conf`;
   `depmod -a 7.3.0-p3s-rescue+`.
4. `dd if=boot-v103-merged7a-hs.img of=/dev/disk/by-partlabel/boot bs=4M conv=fsync`; verify; reboot.
5. Checks: artifact 66 first-boot table; `patches/suspend/README.md` step 0 (power key, RTC alarm, power-off);
   `dmesg | grep -iE 'BCM|i2c|thermal'`; `ls /sys/kernel/tracing/events/{ipi,timer}`. Suspend tests only per that README.
6. Only after 7a is good, repeat steps 3 and 4 with `7b`.

Rollback, while the phone still boots: first restore `/root/modules-before-merged7` and the saved `p3s_*.ko`, remove the
blacklist file and `depmod -a`; then `dd` the saved boot image back and reboot. If the phone does not boot, flashing
the old image from download mode leaves the merged7 module tree in place, which that kernel cannot load (no Wi-Fi,
watchdog or cpufreq modules): reach it over USB, restore the saved module directory and `p3s_*.ko`, `depmod -a`,
reboot.

Before any suspend test, set logind `HandlePowerKey=ignore` and remove compositor power-key bindings (suspend README).

## Skipped or not done
- `p3s-suspend-hook` not packaged (userspace; `patches/suspend/`).
- `p3s_dpkms-pm.ko` is built only; `dp/` is unchanged.

## Left on <build-host> (under `s21Ultra/`)
`out/Image-v103-merged7*`, `out/initramfs-merged7*`, `merged7-in/`, `merged7-scripts/`, `firmware-private/`,
`drivers-oot/`, `dp-merged7/`, `build/ext-merged7*`, `build/merged7-dtb/`.
