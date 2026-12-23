# 88. `merged9`: integration build, one image

2026-12-23. Built and packed only. The phone was not contacted; nothing was flashed or booted. Plan: `plans/merged9.md`.

## Outputs (appended to `out/SHA256SUMS`; `sha256sum -c` passes)
| File under `out/` | sha256 |
|---|---|
| `boot-v103-merged9-hs.img` | `5dedb5a58482dd262a2db18536a397daf97a388aacf6d1bf39b7551d1fbed22a` |
| `modules-v103-merged9.tar.xz` (24 modules) | `e2a99de4b498ab1f49ec1bd827bf965595aa861a8912f20e7c36d6802bcd0809` |
| `extmods-merged9/cs40l25.ko` (= merged8a) | `efb6e947a75e79eb326700744f72cd440f3cd9e6c543be3cf31447233105a98c` |
| `extmods-merged9/exynos2100-acpm-mif.ko` (= 8a) | `edc48667cad4a656c92b61b94177f428526842b621461a2844a31fbbc2c535a0` |
| `extmods-merged9/p3s_clkpeek.ko` (= 8a) | `e467b4b706115534f40a652524771817c26a408e86bd9da21cc92bc3f96598be` |
| `extmods-merged9/p3s_dp.ko` (= 8a) | `fc481e2162b8e7523878d940b2ee5a690f83412080292a909cdeb62d943d7d5c` |
| `extmods-merged9/p3s_dpaudio.ko` (= 8a) | `177981774302be42fa76e90d2b641c74d30d6d5b6858ef0d85a881cd2872b724` |
| `extmods-merged9/p3s_dpkms.ko` (slice 6; same hash as `extmods-panel-s6`, artifact 83) | `815144c4fd67d8c46e0fb2c836bd5088e66b23244c7952fc45d6250a0e1207d0` |
| `extmods-merged9/p3s_panel_probe.ko` (`panel-s3`, = 8a) | `5c464c52781dbfaa68474238db6ab0f2c9b65d6bf4985318dfbb1f0e7963eb6a` |

Also in `out/`, not in `SHA256SUMS`: `Image-v103-merged9-hs` (`93fbb4b1...92e`), `initramfs-merged9.cpio.gz` (`7c36a840...741`).

## Source
Branch `merged9` from `93dc2e937` (merged8a), worktree `src/wt-merged9` (laptop and <build-host>, same hashes; bundled from
<build-host>). Tip `96e72a063`. Nothing pushed. All reverts and patches applied without conflicts (`git am -3`); no ported
patch, so `patches/merged9-ports/` does not exist.

| Commit | Content | DTB `W=1` warnings (base 4) |
|---|---|---|
| `7602e2139` | revert `f4fdb941d` (S Pen DT, `hsi2c_9`, `wacom_avdd`, `p3s_spen.config`) | 4 |
| `37071a4a9` | revert `3fd952c9b` (W9020 driver change) | 4 |
| `97a9ecef5` | revert `9f638aa82` (NFC DT, `p3s_nfc.config`) | 4 |
| `bf1cf3ef0` | modem node `status = "disabled"` | 4 |
| `9f2706da0`, `db4a16f92` | suspend-fix 0001, 0002 | 4, 4 |
| `5ffe4dc5c`, `b7715ef0a`, `ac6b497e4`, `96e72a063` | g3d-dvfs 0001..0004 | 4 each |

The hall switch, CMA, display node and modem reserved-memory fix remain. Config: the build script does not start from
the rescue defconfig, so `EXYNOS_ACPM_CLK` is enabled in `build-merged.sh` itself and checked (`M9_CONFIG_OK`).

## GPU clock risk (artifact 86): no change needed
- `exynos-acpm.c:793-805`: `acpm_probe` registers the clock device and then populates the other children whatever the
  clock probe returns. The gate and PLL clocks are requested only in `exynos2100_acpm_clk_probe` (the child). A failure
  there leaves the GPU deferred and does not reach PMIC, thermal or cpufreq.
- The new `acpm_ipc` -> `cmu_top` fw_devlink: `cmu_top` is `CLK_OF_DECLARE`; `clk.c:5660` sets `OF_POPULATED` and
  `of_clk_add_hw_provider` (`clk.c:5157`) marks it initialised, so no supplier device is waited for. The platform clock
  controller `cmu_hsi0` already has `clocks = <&cmu_top ...>` and works on merged8a.
- This is code reading. It has not booted.

## Checks
| Check | Result |
|---|---|
| Build | rc 0; `BUILD_OK EMBED_OK KO_UNCHANGED` and all config checks; kernel warnings 0 |
| External modules, `W=1` | 6 builds, 0 warnings (`mif` comes from the kernel build) |
| vermagic (31 = 7 external + 24 in tree) | all `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` |
| `.gnu.linkonce.this_module` | `0x480` on all 31 |
| `.config` | `EXYNOS_ACPM_CLK=y`; no NFC, no `TOUCHSCREEN_WACOM_W9000`. No other symbol changed against 8a |
| `-hs` DTB | no wacom/nfc/digitizer node, no `i2c@105e0000`; `modem@14020000` disabled; `cover-switch` present; `haptics@40`; CMA `<0xc000000>`; `display@19f00000`; `samsung,always-on` on `power-domain@15862480`; GPU OPPs 130/221/312 enabled, 403..858 disabled, no voltages; GPU `"gpu"` clock = `acpm_ipc` phandle, index 0; no `mali-supply` |
| Built-in DTB | occurs byte for byte in `Image` |
| Packing | header v3, os 11.0.0 / 2026-01, cmdline as 8a; `avbtool verify_image` as `boot.img` pass (NONE); 67108864 bytes; kernel and ramdisk `cmp` equal |
| Tarball | no nfc or wacom entries |

Not run: `checkpatch`, `dtbs_check`, host tests, any boot.

## Module layout against merged8a
No difference seen: same vermagic and `this_module` size; 23 of 24 in-tree `.ko` byte-identical (only `ufs-exynos.ko`
differs, suspend-fix 0002; it is also in the embedded initramfs); external modules identical except `p3s_dpkms`
(source change to slice 6). `Image` is 25805312 bytes. MODVERSIONS is off, so still switch image, module tree and
external modules together.

## Skipped
`drivers-oot/g3d-acpm`, NFC and wacom modules: not built or shipped, per plan. The live `dp/p3s_dpkms` (other worker)
was not used. No binding YAML update for the ACPM node (as artifact 86).

## New at boot without a module load (against merged8a)
1. **GPU clock:** `exynos2100-acpm-clk` probes, enables `gout_cmu_g3d_switch` and leaves it on; `acpm_ipc` now depends on
   `cmu_top`. No firmware request at 130 MHz (inferred, artifact 86). Panfrost still waits for the opt-in. Expect a
   "dummy regulator" warning for `mali`. **If the ACPM link is wrong, PMIC, thermal and cpufreq may all be missing.**
2. **S Pen bus, `wacom_avdd`, NFC node:** gone. LDO20 is no longer touched.
3. **Modem:** node disabled, `exynos-cpboot` does not autoload, no `cp_power`, no `/dev/cp_rmem*`. Reserved memory stays.
4. **HSI0** stays powered across suspend; **UFS** uses link-off (level 5) in runtime and system PM.

`cs40l25` still autoloads by its DT alias, as on 8a.

## Install and rollback (lead; not run)
The phone runs merged8a. Keep the watchdog armed; rollback set on laptop and phone first.
1. Verify sha256 on the phone; `dd if=/dev/disk/by-partlabel/boot of=/root/boot-before-merged9.img bs=4M`.
2. `cp -a /usr/lib/modules/7.3.0-p3s-rescue+ /root/modules-before-merged9`; save installed external `.ko` files and
   `/etc/modprobe.d/p3s-*.conf`.
3. `tar -C /usr -xf modules-v103-merged9.tar.xz`; replace the external `.ko` where they are installed (one
   `p3s_dpkms.ko` only; it must be this one or the slice 6 one already there).
4. Remove installed `nfc.ko`, `nci.ko`, `nxp-nci*.ko`, `wacom_w9000.ko`, `exynos2100-acpm-g3d.ko` and any
   `modules-load.d` entry or script that loads them. `systemctl disable p3s-modem.service` (it waits for `cp_power`).
   Keep `blacklist p3s_dpaudio`. `depmod -a 7.3.0-p3s-rescue+`.
5. `dd if=boot-v103-merged9-hs.img of=/dev/disk/by-partlabel/boot bs=4M conv=fsync`; verify; reboot.

Rollback if it boots: restore modules and modprobe files, `depmod -a`, `dd` the saved image, reboot. If not: flash
`boot-v103-merged8a-hs.img` from download mode, then restore the module files over USB. For a hang see the
hang-recovery note.

## First-boot checks
1. **ACPM first:** `dmesg | grep -iE 'acpm|Timeout|G3D|defer|cpboot|ufs|hibern8'`; PMIC regulators, thermal zones and
   cpufreq present; `/sys/kernel/debug/clk/acpm_g3d_shader/clk_rate` = 130000000 and
   `gout_cmu_g3d_switch/clk_enable_count` = 1. Stop on any ACPM or probe error.
2. **GPU** (artifact 86 section 6, fan on): `available_frequencies` = 130/221/312 MHz; under load `cur_freq` moves
   between them and BUCK1 follows; no ACPM `Timeout!`, `G3D:` error line, panfrost fault or reset. Session stopped or
   pinned as in that plan.
3. **Idle current against merged8a:** the GPU runtime PM is forbidden by default, and the clock may now stay above
   130 MHz until devfreq lowers it. Measure both at the same brightness and state.
4. Hall switch, haptics, USB, DP, panel as on 8a.
5. **Suspend** (artifact 81, later session): `pm_test=devices`, then `platform`. Pass: no `disable failed`, no
   `hibern8 exit failed`, I/O works; `power-domain@15862480` not powered off. Known likely next failure: DPU domains
   are power-cycled with no DECON/DSIM restore, so the display may stay dark.

## Left on <build-host> (under `s21Ultra/`)
`src/wt-merged9`, `build/v103-merged9-hs`, `build/ext-merged9`, `build/merged9-dtb`, `merged9-in/`, `merged9-scripts/`
(`commits.sh`, `gen.py`, `build.sh`, `all.log`), `out/`.
