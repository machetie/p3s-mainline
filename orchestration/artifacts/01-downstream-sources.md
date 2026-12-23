# Downstream sources for Galaxy S21 Ultra SM-G998B (p3s, Exynos 2100)

Research date: 2026-12-22. Read-only. Repo metadata is from the GitHub/GitLab APIs on that date. Nothing was cloned.

## 0. Read first: mainline p3s ports already exist

Outside this slice (downstream sources), but it changes the plan. Only READMEs and file lists were read, so the "works" claims are the authors' own and UNVERIFIED.

| Repo | What the README claims | Last push |
|---|---|---|
| https://github.com/papadopouloskyriakos/unboundsrv (19 stars) | SM-G998B on mainline 7.3 running Ubuntu 26.04: Wi-Fi BCM4389, BT, UFS, USB3, UWB, modem boot. No audio, GPU, suspend or video out. Patches sit "on top of the mainline port" | 2026-12-21 |
| https://github.com/omnipha/linux-samsung-s21-exynos2100 (1 star) | Linux 7.3 kernel tree for p3s, status in `Documentation/p3s/STATUS.md` | 2026-12-21 |
| https://github.com/andersabra/samsung-p3s-postmarket-port | postmarketOS on the downstream 5.4 kernel: display console, USB net, Wi-Fi | 2026-10-27 |

## 1. Repository table

Primary reference used for all paths below: `exy2100/android_kernel_samsung_universal2100`, branch `lineage-23.2`, commit `34237952ad8c476c274856c997f7c6e4e92a9946`.

### Kernel

| URL | Contents | Default branch | Last push | Stars / fork flag | Why it matters |
|---|---|---|---|---|---|
| https://github.com/exy2100/android_kernel_samsung_universal2100 | LineageOS-style kernel, o1s/t2s/p3s/r9s | lineage-23.2 | 2026-07-21 | 5 / no | Primary: has p3s and t2s DTS, config fragments, panel drivers |
| https://github.com/mzakharo/android_kernel_samsung_exynos2100 | Early (2021) S21 Ultra tree, branch name is a stock release code | 3AUDA | 2021-07-12 | 3 / no | Closest to stock seen: has `exynos2100-p3sxxx_defconfig` and the same 8 p3s DTS files |
| https://github.com/Exynos2100-common/android_kernel_samsung_universal2100 | Stock-layout tree | FWK2 | 2024-09-14 | 0 / no | Has `exynos2100-p3sxxx_defconfig` and the 8 p3s DTS files |
| https://gitlab.com/velpecula/samsung_s5e9840/exynos2100-dtbo | DTBO sources only: o1s, t2s, p3s, r9s | main | 2026-12-08 | 0 | Smallest way to get the p3s overlays |
| https://github.com/FlopKernel-Series/flop_exynos2100_kernel | Custom kernel, S21 family | floppy-main | 2026-11-22 | 25 / no | Maintained community kernel (tree not inspected) |
| https://github.com/FlopKernel-Series/flop_exynos2100_kernel-5.10 | Same on 5.10 | floppy-rebound | 2026-12-21 | 2 / no | Newer base (not inspected) |
| https://github.com/xfwdrev/android_kernel_samsung_ex2100 | "Upstreamed" kernel for exynos2100 | rebased-11 | 2026-12-09 | 35 / no | Most starred (not inspected) |
| https://github.com/haridhayal11/android_kernel_samsung_exynos2100 | exynos2100 kernel | GXDA | 2024-09-16 | 23 / no | Not inspected |

Other kernel repos seen in search, not inspected (`name` branch, last push):
`LeDrew2017/android_kernel_samsung_universal2100` lineage-22.1 2025-01-06; `LOS-2100/android_kernel_samsung_universal2100` FWK2 2025-01-04; `Exy2100-LOS/android_kernel_samsung_universal2100` EWH5 2023-10-04; `Exy2100-LOS/android_kernel_samsung_p3s` lineage-20 2023-08-23; `Rosentti/android_kernel_samsung_p3s` master 2025-09-29; `Hasajapathirana/android_kernel_samsung_p3s` halium-14 2025-08-15; `Hasajapathirana/droidian_kernel_samsung_p3s` main 2025-07-13; `dekukamikix/android_kernel_samsung_exynos2100-ultra` test-only 2021-02-07; `Secondarian/android_kernel_samsung_exynos2100` EWH5 2023-10-01; `exynos-republic/android_kernel_samsung_universal2100` 15-rebase-new 2025-01-04; `FreeRunner4ever/...universal2100` lineage-22 2025-01-12; `corsicanu/...universal2100` android-12.1 2022-12-12; `exynos2100/...universal2100` lineage-20 2022-12-13; `Flopster101/android_kernel_samsung_exynos2100` bringup/5.4.242-android11 2025-03-05; `linux-on-exynos2100/android_kernel_samsung_exynos2100` EWE1-ut13 2023-09-18; `sailinggalaxians/kernel-samsung-exynos2100` ubuntutouch-14.0 2025-04-21.

Further gitlab.com/velpecula/samsung_s5e9840 projects (r9s, i.e. S21 FE): android_kernel_samsung_r9s (lineage-23.2), r9s-5.10, android_device_samsung_r9s, android_device_samsung_exynos2100.

### Device trees (Android)

| URL | Default branch | Last push | Stars | Fork | Note |
|---|---|---|---|---|---|
| https://github.com/sino-Git379/android_device_samsung_p3s | lineage-23.2 | 2026-12-06 | 0 | no | Newest p3s tree; has `configs/audio/mixer_paths.xml`, display and sensor configs |
| https://github.com/exy2100/android_device_samsung_universal2100-common | lineage-23.2 | 2026-06-21 | 0 | no | Common tree; `configs/audio/`, `bluetooth/libbt_vndcfg.txt` |
| https://github.com/LeDrew2017/android_device_samsung_p3s | lineage-20 | 2023-02-15 | 3 | no | |
| https://github.com/Exynos2100-common/android_device_samsung_p3s | lineage-21 | 2024-08-26 | 0 | no | plus `..._universal2100-common` (lineage-22.1, 2024-12-29) |
| https://github.com/Exy2100-LOS/android_device_samsung_p3s | lineage-20 | 2023-10-04 | 1 | no | |

Also seen (p3s): `exynos2100/` (main, 2023-01-27), `ProjectElixir-Devices/` (elixir, 2024-06-12), `Rosentti/` (master, 2025-09-29), `m66ter-sudo/` (main, 2025-11-25), `twrpdtgen/` (stock G998BXXU8EWF1 branch, 2023-06-13). Fork flag is false for every row in this table and for these names.

Forks found by a forks-only search: `Exynos-2100/android_device_samsung_p3s` and `Exynos-2100/android_vendor_samsung_p3s` (both lineage-22.1, Feb 2025, 0 stars, forks of `Exynos2100-common/*`); `The-Unbeyond-Team/android_device_samsung_p3s` (twrp, 2023-03-24, 0 stars, fork of afaneh92); `Keinamvy/local_manifests_p3s` (main, 2025-10-23). Also many forks of the kernel and common trees (e.g. `ExtremeXT/android_kernel_samsung_ex2100`, `Exynos-2100/android_kernel_samsung_universal2100`, `Pandaispro/...universal2100`, `ViP3R-KERNELs/android_kernel_samsung_exynos2100`), not inspected. One search result had its repo name masked by the tool output and is not identified.

### Recovery

| URL | Default branch | Last push | Stars | Fork | Note |
|---|---|---|---|---|---|
| https://github.com/SavedByLight/android_device_samsung_p3s | twrp-12.1 | 2024-07-17 | 0 | no | "Work in progress"; has `prebuilt/{kernel,dtb.img,dtbo.img}` and `recovery/root/` |
| https://github.com/Exy2100-LOS/twrp_device_samsung_p3s | android-11 | 2023-08-23 | 0 | no | Tree not inspected |
| https://github.com/afaneh92/android_device_samsung_p3s | github.io | 2023-12-04 | 9 | no | Only branch is a docs page (README, screenshots, `vbmeta_disabled.tar`), not a source tree |
| https://github.com/xfwdrev/android_device_samsung_exynos2100_ofox | android-12.1 | 2026-07-14 | 0 | no | OrangeFox tree for the SoC; p3s support UNVERIFIED |

### Vendor blobs and stock dumps

| URL | Branch | Last push | Stars / fork | Contents seen |
|---|---|---|---|---|
| https://dumps.tadiphone.dev/dumps/samsung/p3s | `p3sxxx-user-14-UP1A.231005.007-G998BXXSDGXI5-release-keys` (newest G998B) | page shows "2 years" | not checked | 6 builds: G998B XXU3ZUID, XXU3BUKG (A12), XXU8EWF1 (A13), XXSBGXED, XXSDGXI5 (A14), and Korean G998N GXGJ. Full firmware dumps |
| https://gitlab.com/thenoobdevs2024/android_dump_samsung_p3s_G998B_SB | RP1A.200720.012 (A11) | 2024-07-14 | not checked | Full dump; file list checked (below) |
| https://github.com/LeDrew2017/proprietary_vendor_samsung_p3s | lineage-20 | 2023-02-10 | 1 / no | `proprietary/vendor/firmware/`: `wifi/bcmdhd_*`, BT `.hcd` (filenames masked by the tool output), `abox_tplg.bin`, `calliope_*.bin`, `cs35l40-{bot,rcv}-dsp1-spk-prot*.{wmfw,bin}`, `cs40l25a*.{wmfw,bin}`, `uwb/libsr100t_{dev,prod}_fw.bin` |
| https://github.com/LeDrew2017/proprietary_vendor_samsung_universal2100-common | lineage-20 | 2023-02-10 | 0 / no | `proprietary/vendor/etc/libnfc-nxp.conf`, `.../etc/mixer_paths.xml`, `proprietary/vendor/libnfc-nxp_RF.conf` |
| https://github.com/andersabra/firmware-samsung-p3s | main | 2026-10-27 | 0 / no | Stock (Dec 2024 patch) `vendor/firmware/wifi/` with `bcmdhd_sta.bin_c0/_c1`, `bcmdhd_clm.blob`, `nvram.txt*`, plus BT `.hcd`. Per its README |
| https://github.com/exy2100/proprietary_vendor_samsung_universal2100-common | lineage-23.2 | 2026-06-21 | 0 / no | Includes `proprietary/vendor/firmware/abox_tplg.bin` |

The tadiphone A14 branch (G998BXXSDGXI5) `vendor/firmware` page was also checked: it shows `y792_p3.bin`, `w9020_p3_c{0..3}.bin`, `abox_tplg.bin`, `cs35l40-bot*`, `cs40l25a_f0.bin` and a `wifi/` directory.

Files confirmed in the A11 GitLab dump:
- `vendor/firmware/wifi/`: `bcmdhd_sta.bin{,_c0,_c1}`, `bcmdhd_clm.blob`, `nvram.txt`, `nvram.txt_1wk_es4x_c0`, `nvram.txt_4389_33xx`, `nvram.txt_ES*_semco_*`
- `vendor/firmware/y792_p3.bin` (touch), `vendor/firmware/w9020_p3_c{0..3}.bin` (S Pen digitizer)
- `vendor/firmware/nfc/libsn100u_fw.so`, `vendor/firmware/uwb/libsr100t_{dev,prod}_fw.bin`, `vendor/firmware/{abox_tplg,calliope_*,cs35l40-*,cs40l25a_*}.bin`
- `vendor/etc/`: `libnfc-nxp.conf`, `nfc/libnfc-nxp_RF.conf`, `libuwb-{nxp,uci,countrycode,feature}.conf`, `mixer_paths.xml`, `mixer_gains.xml`

Also seen, not inspected: `Exynos2100-common/android_vendor_samsung_p3s` (14, 2024-09-01), `Exy2100-LOS/android_vendor_samsung_p3s` (lineage-20, 2023-10-04), `exynos2100/proprietary_vendor_samsung_p3s` (lineage-20, 2023-01-27), `Rosentti/`, `farsxdev/`, `Hasajapathirana/` `android_vendor_samsung_p3s`, `UN1CA/proprietary_vendor_samsung_exynos2100` (sixteen, 2026-09-20; only 18 entries, none matched).

### Official Samsung source

https://opensource.samsung.com returned HTTP 403 (Cloudflare challenge). **Entry names and versions for SM-G998B are UNVERIFIED**. The only release codes seen are mirror branch names (3AUDA, FWK2, EWH5, GXDA); these are not confirmation of what Samsung publishes. An [XDA article](https://www.xda-developers.com/samsung-galaxy-s21-redmi-note-9t-sony-xperia-1-ii-android-11-kernel-sources/) says Android 11 sources for SM-G998B were released, without package names.

## 2. p3s files (exact paths in exy2100 lineage-23.2)

The GitHub recursive tree listing reported `truncated=true`, but the cut falls inside `tools/` (last directory listed), so `arch/`, `drivers/`, `include/` and `sound/` are complete.

### Naming (there is no `exynos2100-p3s*.dts`)
- SoC base DTS: `arch/arm64/boot/dts/exynos/vendor/exynos2100.dts` with `exynos2100-{audio,camera,cpu,display,dpu,pcie,pinctrl,ufs,usb,usi,...}.dtsi` beside it
- p3s board overlays (`/plugin/`): `arch/arm64/boot/dts/samsung/p3s/p3s_eur_openx_w01_r{02,16,17,18,19,20,21,22}.dts`
- t2s equivalents: `arch/arm64/boot/dts/samsung/t2s/t2s_eur_openx_w01_r*.dts`
- Config fragments: `arch/arm64/configs/samsung/p3s.config` over `arch/arm64/configs/samsung/exynos2100.config`
- Stock-layout defconfig (mzakharo 3AUDA, Exynos2100-common FWK2): `arch/arm64/configs/exynos2100-p3sxxx_defconfig`

### Board revisions (`dtbo-hw_rev` to `dtbo-hw_rev_end`)
r02 = 0x02-0x0f, r16..r21 = 0x10..0x15 (one each), r22 = 0x16-0x20. Compared with r22 by compatible strings: r19, r20 identical set; r21 nearly identical (4 changed lines); r18 to r16 lack some `sec-thermistor` nodes (r16 also lacks `wacom,w90xx`); r02 differs a lot (957 changed lines). The overlay must match the unit's hw_rev; how to read it on the device was not researched.

### Per component (line numbers refer to `p3s_eur_openx_w01_r22.dts`)

| Item | p3s part | Bus | DTS | Driver / files |
|---|---|---|---|---|
| Panel DDIC | **S6E3HAD**, panel `s6e3had_unbound3_a3_s0_default`, 1440x3200 (also a 1080x2400 mode), DSC | - | ddi 9082, panel-drv 9168-9228, name 9223 | `drivers/video/fbdev/exynos/panel/s6e3had/`: `s6e3had.c`, `s6e3had.h`, `s6e3had_unbound3_a3_s0_panel.h`, `..._resol.h`, `..._dimming.h`, `..._hmd_dimming.h`, `..._mdnie.h`, `..._aod_dimming.h`, `..._copr.h`, `..._irc.h`, `..._aod_panel.h`; common `panel_drv.c`. `CONFIG_EXYNOS_DECON_LCD_S6E3HAD=m` |
| Display PMIC | S2DOS05 (hsi2c, 0x60) | hsi2c_1 | 1039-1089 | `drivers/regulator/s2dos05/s2dos05.c` |
| Touch | Samsung LSI `slsi,slsi_ts`, i2c 0x48, fw `y792_p3.bin` | hsi2c_8 | 1551-1578 | `drivers/input/sec_input/slsi/` (`slsi_core.c`, `slsi_fn.c`, `slsi_fw.c`, `slsi_reg.h`), `CONFIG_TOUCHSCREEN_SLSI=m` |
| S Pen digitizer | Wacom `wacom,w90xx`, i2c 0x56, `ic_type 0x233c` (W9020 firmware) | hsi2c_9 | 1861-1928 | `drivers/input/wacom/`: `wacom_i2c.c`, `wacom_i2c_sec.c`, `wacom_i2c_elec.c`, `w9020_flash.c`, `wacom_reg.h`. `CONFIG_INPUT_WACOM=m`, `CONFIG_EPEN_WACOM_W9020=m` |
| Wi-Fi | **BCM4389** on PCIe (confirmed by config) | PCIe | wlan 2494-2500 (enable/host-wake GPIOs) | `drivers/net/wireless/broadcom/bcmdhd_101_18/` (selected by `CONFIG_BCM4389` in `broadcom/Makefile`) |
| Bluetooth | BCM4389, `samsung,bcm43xx` rfkill node | - | 3201-3207 | `CONFIG_BT_BCM43XX=m` |
| Fuel gauge / charger | MAX77705 (charger, gauge, MUIC, PD); PCA9468 direct charger (0x57) | hsi2c_2 (both) | 511, 1374-1392, 1094-1105 | `drivers/battery/fuelgauge/max77705_fuelgauge/`, `drivers/battery/charger/max77705_charger/`, `drivers/battery/charger/pca9468_charger/` |
| Wireless charging | IDT MFC (0x3b) | hsi2c_3 | 1757-1786 | `drivers/battery/wireless/mfc_charger.c` |
| Haptics | Cirrus CS40L25A (0x40) | hsi2c_0 | 715-737 | `drivers/vibrator/cs40l2x/cs40l2x.c` |
| Speaker amps | 2x CS35L41 (0x40 right, 0x41 left) | hsi2c_19 | 10015, 10056 | `sound/soc/codecs/cs35l41.c`, `cs35l41-i2c.c`; machine `sound/soc/samsung/unbound_prince.c`; ABOX `sound/soc/samsung/abox/` |
| Fingerprint | Qualcomm QBT2000 (chipid QBT2608) | - | 559-573 | `drivers/fingerprint/qbt2000_common.c`, `qbt2000_spidev.c` |
| UWB | NXP SR100 (SPI) | spi_10 | 1671-1691 | `drivers/uwb/sr100.c` |
| NFC / eSE | `pn547` compatible at 0x2b (SN100U feature and firmware), eSE `p61`, `sec_k250a` | NFC hsi2c_6; p61 spi_5; k250a hsi2c_31 | 2075-2090, 1996-2005, 1721 | `drivers/nfc/pn547.c`, `p61.c`, `drivers/nfc/snvm/sec_k250a.c` |
| Sensor hub / GNSS | Broadcom `ssp,BCM4773` (SPI) | spi_7 | 1481-1510 | `drivers/sensorhub/brcm/` |
| Rear ALS | AMS TSL2510 (0x29) | hsi2c_6 | 1815-1832 | `drivers/optics/tsl2510.c` |
| Grip | DTS node `sx9360` (config also sets `SENSORS_SX9364`) | hsi2c_13 | 10172 | `drivers/sensors/sx9360.c` |
| Laser AF | ST VL53L5 (SPI) | spi_16 | 10241, 7454 | `drivers/sensors/vl53l5/`, `.../laser_af/is-laser-af-vl53l5.c` |

**Line numbers apply to exy2100 only.** `p3s_eur_openx_w01_r22.dts` has a different blob SHA in all three repos checked, and the FWK2 and 3AUDA files are about 13.6k lines (versus 10.4k) with about 11.7k differing lines. They show the same touch firmware name, panel name, `wacom,w90xx` and `bcm43xx` entries. The full property-level difference was not analysed; prefer the version matching your firmware generation.

## 3. t2s versus p3s

Method: `diff` of `p3s.config` against `t2s.config`, compatible-string set diff and a per-node property diff of the two r22 overlays (node filter limited to the components above; battery output truncated in places).

### Different
| Item | t2s | p3s |
|---|---|---|
| Panel | S6E3FAB, `s6e3fab_unbound2_a3_s0`, 1080x2400 | S6E3HAD, `s6e3had_unbound3_a3_s0_default`, 1440x3200 |
| Panel extras | no `poc_spi` pinctrl; ddr-vddr 1.6 V (0x186a00) | `poc_spi_default` pinctrl; ddr-vddr 1.8 V def, 1.5 V lpm |
| Wi-Fi/BT | BCM4375, `bcmdhd_101_16` | BCM4389, `bcmdhd_101_18` (enable and BT GPIOs identical) |
| S Pen | none | Wacom at 0x56 with its own pinctrl (`epen_int_active`, i2c bus) |
| Touch (same IC, address, IRQ, supplies) | `y792_t2.bin`, `afe_base 0x115` | `y792_p3.bin`, `afe_base 0x116` |
| Laser AF | none | VL53L5 |
| Cameras (CIS drivers that differ) | 2LD, GW2 | GH1, HM1, HM3, plus rear3/rear4 EEPROM nodes |
| Battery | `battery_full_capacity` 4800, float 0x1144 | 5000, float 0x1130; different fuel-gauge model tables, charge and thermal tables |
| Direct charger | itopoff 0x61a80 | 0x7a120 |
| Wireless charging | FOD tables | different FOD tables |
| Fingerprint | position "31.12,..." | "33.79,..." |
| Rear ALS | vdd_1p8 = `s_l20_reg` | vdd_1p8 = `l27_reg` (`s_l20_reg` feeds Wacom AVDD) |
| Grip sx9360 | own thresholds | different thresholds |
| Sensor hub | own axis/mag/thermistor calibration | different (`ssp-acc-position`, `ssp-ap-type`, mag array) |

### Same (no node difference in r22 diff, or same compatible and properties shown)
S2DOS05, MAX77705, CS35L41 pair, CS40L25A, NXP SR100, `pn547`, `p61`, BCM4773 bus, TSL2510 address and IRQ, wlan and BT GPIOs.

Note on the t2s mainline README as summarised by the fetch tool: it listed "S2DOS05" as touch. The downstream t2s DTS shows S2DOS05 is the display PMIC and touch is `slsi_ts`. The summary also said "S6E3FA/B"; the downstream config says S6E3FAB.

## 4. Gaps
- Samsung official packages: not accessible (403).
- Community kernels other than the three with verified DTS paths were not opened.
- `drivers/sensorhub/brcm/` and sound driver internals were located by path, not read.
- Whether p3s `.hcd` variants match your module vendor needs the device itself.
- sr.ht and Gitea instances were not searched. Codeberg search returned HTTP 429 on two attempts.
- gitlab.com search finds only project names; dumps elsewhere under other names may exist.

## Could not access

| URL | Problem | What was wanted |
|---|---|---|
| https://opensource.samsung.com/uploadSearch?searchValue=SM-G998B | HTTP 403, Cloudflare challenge (curl too) | Kernel source entry names, versions, zip filenames for SM-G998B |
| http://web.archive.org/web/20250725122642/https://opensource.samsung.com/uploadSearch?searchValue=SM-G998B | Loads, but the archived page yields no entries (JS or challenge page) | Same, from the Wayback snapshot |
| https://opensource.samsung.com/uploadList?menuItem=mobile&classification1=mobile_phone | HTTP 403 | Same |
| https://codeberg.org/api/v1/repos/search?q=p3s (and q=exynos2100, universal2100, s5e9840; web equivalent https://codeberg.org/explore/repos?q=exynos2100) | HTTP 429 / refused under load | Codeberg repos with p3s or exynos2100 material |
