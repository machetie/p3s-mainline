# Mainline / upstream-oriented efforts for Exynos 2100 and modern Exynos flagships

Researched 2026-12-22 (read-only). Columns: branch / last push / stars / fork.
Dates are 2026 unless shown. "Per README" = the project's own claim; nothing was tested on hardware by this research.
GitHub URLs are https://github.com/<name>.

## Headline
A mainline tree for **p3s (SM-G998B) already exists**: omnipha/linux-samsung-s21-exynos2100, with a second
project (papadopouloskyriakos/unboundsrv) built on it. The t2s port is not the closest starting point.

## A. Exynos 2100 mainline ports

| Repo | branch / push / stars / fork | What it is | Reuse for p3s |
|---|---|---|---|
| [omnipha/linux-samsung-s21-exynos2100](https://github.com/omnipha/linux-samsung-s21-exynos2100) | main / 12-21 / 1 / no (history-less import) | Linux 7.3 for p3s. Has `arch/arm64/boot/dts/exynos/exynos2100-p3s.dts` + `exynos2100.dtsi`, `p3s_rescue_defconfig`, `p3s-rescue/` build/flash scripts. Per [STATUS.md](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/Documentation/p3s/STATUS.md) (one unit): UFS, USB, Wi-Fi BCM4389, BT, touch, backlight, GPU (opt-in), battery, RTC work; display is simpledrm 1440x3200@60; no audio, suspend, native DPU, camera; modem not working/measured. Base credited to maxxponyata linux-o1s. Feature branches and open issues (modem #252-256, panel wake #225). Developed with coding agents | Direct: same device |
| [papadopouloskyriakos/unboundsrv](https://github.com/papadopouloskyriakos/unboundsrv) ([howto](https://github.com/papadopouloskyriakos/unboundsrv/blob/main/docs/howto.md)) | main / 12-21 / 19 / no | p3s Ubuntu 26.04 headless server on mainline 7.3, on top of omnipha. 4 patches (USB3 host + DP altmode entry, ACPM thermal+cpufreq, HW watchdog, S2MPS23 RTC + UWB SPI), modules p3s-poweroff, p3s-cpif. Per README: CPUfreq, USB3, UFS HS-G3, UWB; modem boots and answers, no registration tested; no GPU, audio, video out, suspend | Direct: patches and a flashing howto |
| [maxxponyata-sys/linux-o1s](https://github.com/maxxponyata-sys/linux-o1s) | main / 11-14 / 1 / no | o1s on 7.4-rc2 as `git format-patch` series (pinctrl, ACPM, S2MPS23/24 regulator, G78 panfrost + coherency, DTS, USB PHY, S6SY792). Booted by U-Boot from recovery. Per README: no Wi-Fi, battery, audio, UFS not listed as working (rootfs over USB NBD) | Cleanest, most upstream-shaped patches |
| maxxponyata-sys/{exynos2100-pinctrl, -acpm, -usb-phy, -o1s-dts, s2mps2x-acpm-regulator, panfrost-mali-g78, mesa-panfrost-g78, s6sy792-touchscreen} | main / 11-14 / 0 / no | The same patches split one driver per repo | Cherry-pick per subsystem |
| [maxxponyata-sys/u-boot-o1s](https://github.com/maxxponyata-sys/u-boot-o1s) | o1s / 11-14 / 0 / fork of u-boot/u-boot | U-Boot v2027.01-rc2 as second stage from `recovery` (boot header v2), runs at EL1; framebuffer, volume keys, pinctrl; no UFS/USB/UART | Board port template for p3s (panel, DTBO, memory map differ) |
| [jimmycarles9991-glitch/t2s-mainline-linux](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux) | main / 12-18 / 3 / no | t2s (S21+), kernel base `e767a4ea70a3` (tree reports 7.3-rc5). `bootloader/` s21stub + pack.py into `boot`; out-of-tree drivers (UFS, USB2 PHY, ACPM PMIC/cpufreq/thermal, ABOX audio, DP-out, MUIC, NFC); `kernel/cpif-p3s/` modem module; `docs/`. Releases v119..v126; 0 forks, 0 issues, no discussions, only `main` | Audio (speaker), DP-out, stub loader. Deltas: BCM4375 and s6e3fab panel; p3s has BCM4389 and s6e3had 1440x3200 |
| [Leandro-74/o1s-mainline](https://github.com/Leandro-74/o1s-mainline) | main / 12-22 / 1 / no (derivative, not a GitHub fork) | t2s port adapted to o1s; Arch ARM + GNOME on UFS per README; no forks | Shows how much must change to retarget the t2s tree to a sibling |
| [jimmycarles9991-glitch/s21xnu](https://github.com/jimmycarles9991-glitch/s21xnu), [rguisantos/s21xnu](https://github.com/rguisantos/s21xnu) (fork), [rguisantos/S21-baremetal](https://github.com/rguisantos/S21-baremetal) | main / 12-06, 12-12, 12-11 / 2, 0, 1 | XNU/iOS, not Linux. s21xnu README: S21+ XNU bring-up (rguisantos fork README not read); S21-baremetal targets p3s, boots from BOOT via S-Boot | Hardware notes (S-Boot loader contract, HZC2 boot metadata, registers) |
| [PhialsBasement/s21-modem](https://github.com/PhialsBasement/s21-modem) | main / 12-07 / 10 / no | p3s modem userspace (data, VoLTE, SMS, ModemManager) + `port/pmaports/device-samsung-p3s`. Uses the **downstream** `linux-samsung-p3s` kernel | Modem userspace over cpif; pmOS device package draft |
| [SalaniLeo/postmarketos-s21plus](https://github.com/SalaniLeo/postmarketos-s21plus) | main / 12-01 / 1 / no | pmOS on t2s with the **downstream** p3s ProtonPlus 5.4 tree; PanVK on G78 | Userspace/Mesa only |
| [pulpoff/vibeos](https://github.com/pulpoff/vibeos) | main / 12-22 / 6 / no | Debian phone OS for used phones; matched the `samsung,exynos2100` code search. S21 support and kernel type UNVERIFIED | Possibly userspace |

Forks checked: t2s none; linux-o1s none; unboundsrv one (NileshChandekar, pushed 12-12, no own commits checked: UNVERIFIED);
omnipha none; s21-modem one (neuroradiology); z3s one (N1709). Commits-ahead compare was not run.
`gh search code '"samsung,p3s" --extension dts'` was empty.

## B. Sibling / neighbouring SoC ports

| Repo | branch / push / stars / fork | What | Reuse |
|---|---|---|---|
| [Bentlybro/z3s-mainline-linux](https://github.com/Bentlybro/z3s-mainline-linux) (identified by exact name match; link from t2s docs not confirmed) | main / 08-18 / 8 / no | S20 Ultra, Exynos 990, 6.12: UFS, Wi-Fi, BT, G77, cpufreq, charger; uses uniLoader | Method and ACPM/S2DOS05/PCIe/poweroff findings |
| [N1709/z3s-mainline-linux](https://github.com/N1709/z3s-mainline-linux) | main / 08-18 / 1 / fork | Fork of the above | none seen |
| [exynos990-mainline/linux](https://github.com/exynos990-mainline/linux) | ufs-testing / 05-18 / 4 / fork | E990 upstreaming tree | UFS/clk patterns |
| [exynos990-mainline/lk3rd](https://github.com/exynos990-mainline/lk3rd) | dev / 06-28 / 22 / no | Testing bootloader for Exynos | lk2nd-style route; 2100 support UNVERIFIED |
| [exynos990-mainline/u-boot](https://github.com/exynos990-mainline/u-boot) | master / 2025-07-29 / 0 / fork | E990 U-Boot | reference |
| [omnipha/linux-samsung-s20-note20-exynos990](https://github.com/omnipha/linux-samsung-s20-note20-exynos990) | main / 12-20 / 1 / fork of exynos990-mainline | E990 mainline | reference |
| [omnipha/linux-samsung-s10-exynos9820](https://github.com/omnipha/linux-samsung-s10-exynos9820) | main / 12-22 / 0 / no | S10, 7.3 | reference |
| [exynos9820-mainline/linux](https://github.com/exynos9820-mainline/linux), [uniLoader](https://github.com/exynos9820-mainline/uniLoader) | master / 2024-02 and 2023-01 / 2, 1 / forks | Older E9820 effort | low |
| [proshiv85-byte/exynos8895-mainline](https://github.com/proshiv85-byte/exynos8895-mainline) | main / 12-22 / 5 / no | S8+ mainline | low |
| [exynos-linux](https://github.com/exynos-linux) org: device-template, samsung-gtactive3, usb-debug | gtactive3 main / 11-22 / 4 / no; others not individually checked | pmOS "Duranium" on upstream kernels for Exynos devices | Packaging/CI template |
| [stormtroopxyz/y2sios](https://github.com/stormtroopxyz/y2sios), [N1709/z3sios](https://github.com/N1709/z3sios) | main / 10-27, 11-06 / 5, 1 / no | XNU on E990 via Mu-Silicium UEFI. Not Linux | E990 driver notes |

Also found by repo search (metadata only, contents not reviewed):

| Repo | branch / push / stars / fork | What (repo description) |
|---|---|---|
| [N1709/mainline_kernel_samsung_z3s](https://github.com/N1709/mainline_kernel_samsung_z3s) | main / 09-19 / 1 / no | no description |
| [victorpivotto-cloud/r8s-mainline](https://github.com/victorpivotto-cloud/r8s-mainline) | master / 10-03 / 1 / no | S20 FE E990, 6.12; Wi-Fi over S2MPU, E990 PCIe MSI |
| [pulpoff/linux-r8s](https://github.com/pulpoff/linux-r8s) | main / 12-20 / 1 / no | S20 FE E990, 7.2.15 |
| [JeyKul/s22u-mainline](https://github.com/JeyKul/s22u-mainline) | main / 11-29 / 2 / no | S22 Ultra, Exynos 2200 (b0s) |
| [bshbsh404/galaxy-s20fe-mainline-linux](https://github.com/bshbsh404/galaxy-s20fe-mainline-linux), pulpoff/linux-beyond0lte, EithanAsulin/exynos-9825-mainline-linux, Redminote11tech/exynos9820-mainline-android | not checked (UNVERIFIED) | E990 / E9820 / E9825 ports |

No x1s/y2s/c1s/c2s "mainline"-named Samsung repo came up. Repo search does not prove absence: code search for
`exynos2100.dtsi` and `samsung,exynos2100` missed omnipha even though it has both files, so **further p3s/o1s
trees cannot be ruled out**.

## C. Boot-chain tooling

| Repo | branch / push / stars | Status for Exynos 2100 |
|---|---|---|
| [ivoszbg/uniLoader](https://github.com/ivoszbg/uniLoader) | master / 12-19 / 163 | Tree has `soc/exynos/exynos990.c`; no 2100/p3s/o1s/t2s file matched. A port would be new work |
| s21stub (in t2s repo `bootloader/`) | see above | Works on t2s per README; also used by o1s-mainline |
| omnipha `p3s-rescue/scripts/package-bootimg.sh` | see above | p3s: Android **header v3** boot.img, Image with embedded `exynos2100-p3s.dtb` + initramfs, stock S-Boot, only `boot` written. Closest to our need |
| U-Boot | maxxponyata-sys/u-boot-o1s; upstream [exynos-mobile](https://github.com/u-boot/u-boot/blob/master/doc/board/samsung/exynos-mobile.rst) | o1s: early. Conflict: linux-o1s says it boots via u-boot-o1s, u-boot-o1s README says booting Linux is untested. Upstream `exynos-mobile` is a generic ARMv8 board chain-loaded by S-Boot/S-LK with DTBs in a FIT; no Exynos 2100 mention found, but usable as a base (inference) |
| [Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) | main / 12-22 / 677 | `Silicon/Samsung` has S5E7870/7885/8895/9810/9820/9830/9945 packages, **no S5E9840**; no p3s/o1s/t2s platform |
| [idklelpigeon/AstolfoEFI](https://github.com/idklelpigeon/AstolfoEFI) | main / 12-15 / 2 | Mu-Silicium derivative with `Silicon/Samsung/S5E9840Pkg` and a `build-o1s.yml` workflow; no o1sPkg seen under `Platforms/Samsung`. Boot status UNVERIFIED. Base for p3s UEFI |
| [EDK2-ports/edk2-exynos2100](https://github.com/EDK2-ports/edk2-exynos2100) | main / 2025-05-25 / 0 | README only: empty placeholder |
| EDK2 on t2s | [docs/S21_Exynos2100.md](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/S21_Exynos2100.md) | Doc records experimental `T2sPkg` EDK2 builds; no such package in the public tree |

AstolfoEFI carries the upstream Project Silicium Discord link (https://discord.gg/Dx2QgMx7Sv). No Matrix/Telegram/Discord links matched in the READMEs of omnipha, t2s, linux-o1s, o1s-mainline, unboundsrv, z3s, s21-modem, uniLoader (regex check only).

## D. Downstream sources (not mainline; DTS/driver reference for p3s)
Found by code search, metadata not verified (UNVERIFIED) except where noted:
exy2100/android_kernel_samsung_universal2100 (p3s board revisions up to r22), Exy2100-LOS/android_kernel_samsung_p3s,
[xfwdrev/android_kernel_samsung_ex2100](https://github.com/xfwdrev/android_kernel_samsung_ex2100) (verified: rebased-11, 12-09, 35 stars; "upstreamed" means newer downstream base),
FlopKernel-Series/flop_exynos2100_kernel (floppy-main, 11-22, 25), Hasajapathirana/droidian_kernel_samsung_p3s (main, 2025-07-13),
GitLab velpecula/samsung_s5e9840/{android_device_samsung_exynos2100, exynos2100-dtbo}.

## postmarketOS
- pmaports moved: gitlab.postmarketos.org now 308-redirects to gitlab.nura.eco ([nura/pmaports](https://gitlab.nura.eco/nura/pmaports)); wiki to wiki.nura.eco.
- Full `device/` listing of `main` (1501 entries): **no device-samsung-p3s/o1s/t2s and no exynos2100 package**. Control: other Samsung Exynos entries do appear (exynos9820, exynos7870/850 kernels).
- MR search for exynos2100/o1s/t2s/"Galaxy S21": empty; "p3s" returned only an unrelated Qualcomm MR. No `device/` entry of any prefix matched p3s/o1s/t2s/2100. Forks and unmerged branches were not searched.
- Wiki: [S21 Ultra](https://wiki.nura.eco/wiki/Samsung_Galaxy_S21_Ultra_(samsung-p3s)) says booting = no, packaged = no, "reboots in less than a second after boot, bootloader issue?". This **conflicts** with omnipha/unboundsrv; the page is probably stale (inference).
  [S21 (o1s)](https://wiki.nura.eco/wiki/Samsung_Galaxy_S21_5G_(samsung-o1s)) says booting = yes, packaged = no, and warns that One UI 8+ removes bootloader unlock. No "Samsung Exynos 2100 (exynos2100)" SoC page under that title.

## Upstream status of exynos2100
- torvalds/linux (master c912c0c963de, 2026-12-22, tags up to v7.4): **no exynos2100 support**. No DTS in [dts/exynos](https://github.com/torvalds/linux/tree/master/arch/arm64/boot/dts/exynos), no `clk-exynos2100.c`; code search for "exynos2100" empty.
- linux-next `dts/exynos` listing: no 2100/9840 file.
- Patches: patchwork linux-samsung-soc subject search `q=exynos2100` and `q=s5e9840` both returned `[]`. lore.kernel.org answered 403, so "no series ever posted" is **not established**.

Upstream neighbours (DTS present): exynos990 (c1s, r8s, x1s, x1slte), exynos2200 (g0s), exynos9810, 8895, 850, 8855, 7870, 7885, autov9, autov920, google/gs101.

| Subsystem | In mainline | For 2100 |
|---|---|---|
| Pinctrl | samsung pinctrl (no 2100 bank tables) | Reused: linux-o1s added bank tables |
| ACPM | `exynos-acpm*.c` (dvfs, pmic, tmu); only compatible `google,gs101-acpm-ipc`; `clk-acpm.c` | Reused: linux-o1s drives 2100 with it (small patch) |
| USB PHY | `phy-exynos5-usbdrd.c`: gs101, 990, 2200 etc. | Reused: gs101-style block with own PMU offsets |
| Touch | `s6sy761` | Reused with S6SY792 patch |
| PMIC | `sec-acpm.c` binds s2mpg10/11 only; no S2MPS23/24 | `s2mps2x-acpm-regulator.c` (linux-o1s, also in omnipha) |
| Clock | `clk-exynos990.c`, `clk-exynos2200.c`, `clk-gs101.c`; no 2100 | **omnipha has `drivers/clk/samsung/clk-exynos2100.c`** (linux-o1s has no CMU driver) |
| UFS | `ufs-exynos.c`: gs101, exynos7, autov9, autov920, fsd; no 2100 | **omnipha adds `samsung,exynos2100-ufs` to `ufs-exynos.c`** (STATUS: UFS passes stress); t2s instead wrote `ufs-e2100` |
| SysMMU | `exynos-iommu.c` (`samsung,exynos-sysmmu`) | omnipha `exynos2100.dtsi` has a `samsung,sysmmu-v8` node; driver support UNVERIFIED |
| DECON/DSIM | DRM has decon for 5433/7 and `exynos_drm_dsi` | No 2100 binding (omnipha STATUS); ports use bootloader framebuffer or out-of-tree scanout |
| GPU | panfrost | G78 ID and Mesa model need patches (linux-o1s, t2s) |

## Closest prior art for p3s (ranked)
1. **omnipha/linux-samsung-s21-exynos2100**: same device, in-tree DTS, Exynos 2100 clock and UFS support, mainline 7.3, stock S-Boot.
2. **papadopouloskyriakos/unboundsrv**: same device, adds cpufreq/thermal, USB3, watchdog, RTC, documented install.
3. **maxxponyata-sys/linux-o1s + u-boot-o1s**: the base of (1); clean per-subsystem patches, best for upstreaming.
4. **jimmycarles9991-glitch/t2s-mainline-linux**: widest feature set (audio, DP-out, 120 Hz) but S21+ and large blob patch `0100-t2s-intree.patch`; Leandro-74/o1s-mainline shows a retarget.
5. **PhialsBasement/s21-modem** (p3s, downstream kernel): modem userspace and pmOS package.
6. **Bentlybro/z3s-mainline-linux**: Exynos 990 Ultra; method reference.

Ranking is judgement from READMEs and trees. Licences: check before copying (kernel code GPL-2.0).

## Could not access
- https://lore.kernel.org/linux-samsung-soc/?q=exynos2100&x=A (403) - posted Exynos 2100 patch series
- https://lore.kernel.org/all/?q=exynos2100&x=A and https://lore.kernel.org/all/?q=exynos2100 (403) - same
- https://lore.kernel.org/all/?q=s5e9840&x=A (403) - same, by SoC number
- https://codeberg.org/explore/repos?q=exynos (search API answered 429 twice; also wanted q=exynos2100, p3s, uniloader) - Codeberg mainline ports
- https://sr.ht/projects?search=exynos (200 but the search filter had no effect; inconclusive) - sourcehut projects
