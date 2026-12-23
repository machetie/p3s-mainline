# 59. Exynos 2100 vendor sources: what is useful for p3s

Researched 2026-12-23, read-only. The phone was not touched. No kernel tree was cloned (single files fetched).

Labels: **[V]** verified (read in the linked file or API reply), **[I]** inferred, **[A]** assumed.

`F` = https://github.com/FlopKernel-Series/flop_exynos2100_kernel/blob/dc17ad08a8 (Android downstream 5.4; line numbers valid at that commit).
`SDT` = stock DTB decompiled from `stock/HZC2-XSA/vendor_boot.img` (artifact 31; copy at `/tmp/claude-1000/s/567814086368/scratchpad/st/s.dts`, not durable). `FDT` = `F/arch/arm64/boot/dts/exynos/exynos2100.dts`, `FP3` = `F/arch/arm64/boot/dts/exynos/samsung/p3s/p3s_eur_openx_w01_r22.dts` (rev `0x16`..`0x20`; other p3s revisions r02, r16-r21 sit beside it). Both look like **decompiled DTBs** (numeric phandles, `0xffffffff` placeholders resolved by `__fixups__`), not Samsung's commented dtsi [I].

## 0. Short answer

- **Flop is the most useful single tree:** vendor drivers for A to E plus p3s board DTs [V]. Its DT is **edited** (MIF floor, GPU 949 MHz): take DT numbers from the stock DTB; the values below were checked against it.
- **Vendor DP does not idle deeply either.** With DP on it blocks SICD (and DSU-off) and holds MIF at 1352 MHz or more. [V source; runtime not observed]
- **Thermal trips in the DT are placeholders.** The vendor driver overwrites them at boot from **ECT** tables the bootloader leaves at `0x90000000`; our DT already reserves that region. [V]
- **UN1CA** is One UI custom-ROM work. Its "vendor" repo ships Samsung firmware as release assets. No new device tree.
- **Bluetooth:** our DT already matches the vendor wiring. The DT is unlikely to be the fault. [I]
- No mainline display, audio or charger driver for 2100 turned up in these three places.

## A. Heat

### What the vendor does for display / DP
- Normal DSI (panel) QoS: INT 400 MHz and MIF 546 MHz for WQHD high-fps, else INT 200 MHz; DISP = hs_clk/16 (about 92 MHz for hs 1462). [V] `F/drivers/video/fbdev/exynos/dpu30/bts.c#L610-L642`
- **DP active:** pixel clock >= 500 MHz: MIF 1794, INT 534, DISP 533 MHz plus a BTS scenario. Below: the DP branch adds **MIF 1352 MHz**, on top of `dpu_bts_set_bus_qos()` (run before the output-type branch) which already asks INT 200 or 400 MHz; DISP then follows `dpu_bts_calc_bw`. Released to 0 on DP stop. [V] `bts.c#L988-L1012`, `#L1040-L1075`. `CONFIG_DECON_BTS_LEGACY=y` in `F/arch/arm64/configs/exynos2100-unified_defconfig`. (MIF 1352 was already noted in artifact 54.)
- DSI hibernation drops the display's INT/DISP requests to 0 (`bts.c#L1081-L1100`); the release path does nothing for DP. [V]
- DP registers an "idle-ip" and marks itself busy while on: `displayport_drv.c#L2760` ("block to enter SICD mode"), `#L1710` (unblock), `#L5070-L5074` (`io_cc=1`). [V] A busy io-coherent IP blocks both system (SICD) and DSU-off (DSUPD) modes: `F/drivers/soc/samsung/exynos-cpupm.c#L255-L281`, `#L711-L717`. [V]

### Idle states
`exynos-cpupm` node (FDT line 13995): `cpd_cl0/1/2` (cluster off), `dsupd`, `sicd`, each target residency 10000 us. [V] These are vendor-driver modes, not PSCI DT states (artifact 31). For the DP case only CPU/cluster-off are relevant [I].

### Devfreq (bus clocks)
Field order of `freq_info` = initial, default QoS, suspend, **min, max**, reboot: `F/drivers/devfreq/exynos/exynos-devfreq.c#L1667-L1672`. [V] kHz units [I]. All ACPM channel / DVFS handles below are from the DT.

| Domain | **stock** initial / min / max (SDT 19326-19410) | Flop | boot lock (stock = Flop) | `dfs_id` |
|---|---|---|---|---|
| MIF | **3172000 / 421000 / 3172000** | 546000 / 546000 / 3172000 | 40 s at 3172000 | 0xb040000 |
| INT | 800000 / 80000 / 800000 | same | 40 s at 800000 | 0xb040001 |
| INTCAM | 620000 / 620000 / 690000 | same | - | 0xb04000c |
| DISP | 663000 / 50000 / 663000 | same | - | 0xb040007 |

MIF and INT are set through ACPM (`use_acpm`, `acpm-ipc-channel = 1`); DISP has no `use_acpm`. [V] MIF governor `target_load`, stock (SDT 19345): `"60 676000:84 845000:90 1014000:95 1352000:97 2028000:99"`; Flop retuned it (commits 1a7af0fce0, a18430669f). [V] Artifact 58 had already reported the stock MIF range.

### Power domains (FDT lines 3000-3292)
aud, csis, vpc, itp, dns, hsi0, dpub, dpuf0, dpuf1, vpd0, vpd1, embedded_g3d, m2m, mcsc, mfc0, mfc1, npus, npu00, npu01, npu10, lme, embedded_ssp, taa, mcfp0, mcfp1, vts, yuvpp. Only **dpuf0 and dpuf1** are `pd-boot-on`. [V] What the vendor actually leaves on with DP out was not observed; display (dpub/dpuf*) and hsi0 are expected [I]. The vendor node names are **not** register offsets: against `cal-if/exynos2100/flexpmu_cal_local_exynos2100.h`, AUD matches (0x1880), CSIS/VPC/DNS are 0x100 higher than the node name, G3D status is 0x2304 (node 0x2280, ours 0x2300). Take PMU offsets from cal-if. [V]

GPU: Mali runtime power-off delay is 50 ms (`gpu_runtime_pm_delay_time`, SDT 3470); **stock** range 130-858 MHz (`gpu_min_clock`/`gpu_max_clock`, SDT ~3455); Flop's 949 MHz row is its own. [V] Our base already has GPU devfreq (82.875-130 MHz OPPs) and GPU cooling maps (artifact 57), so the GPU is capped low already.

### Thermal
DT trips (**defaults only**, see next bullet). Identical in stock (SDT 19867-20373) and Flop (FDT 20165): [V]

| Zone | trips (C) |
|---|---|
| BIG, MID | 20, 60, **70 (passive, control)**, 95, 100, 105, 110, 115 hot |
| LITTLE | 20, 76, 81, 86, 91, 96, 101, 115 |
| G3D | 20, 65, **70 (passive)**, 95, 100, 105, 110, 115 |
| ISP | 20, 95, 100, 105, 110, 115, 115, 115 |
| NPU | 20, 76, 81, 86, 91, 96, 101, 115 |

- At probe the driver reads ECT `BLOCK_AP_THERMAL` and calls `set_trip_temp` per range, with per-range max frequency and hotplug flags; `BLOCK_PIDTM` supplies PI parameters. [V] `F/drivers/thermal/samsung/exynos_tmu_v2.c#L2304-L2345`, `#L2361-L2500`. **The real stock temperatures and frequency caps are in ECT, not in source.**
- Flop adds default offsets on top: BIG/MID -10 C, LITTLE -8 C, G3D -13 C (`exynos_tmu_v2.c#L783-L786`). Flop-only, not stock. [V] (Commit 183e9ab3c4 first set GPU -19; since relaxed.)
- CPU cooling: `cpu_cooling.c`, `gpu_cooling.c` in the same directory; frequency table e.g. LITTLE at FDT 14084 (Flop-edited: `cff9674b3b` exposes lower CPU frequencies, `5625afe846` overclock; not stock). [V]

### Ours, for comparison [V, `src/wt-extdisp`]
`arch/arm64/boot/dts/exynos/exynos2100.dtsi:1550` already has thermal zones (CPU: 70/95/110 with cooling maps; zones 3-6 start at 95), GPU cooling maps in `exynos2100-p3s.dts` (artifact 57), `clk-exynos2100.c`, `clk-acpm.c`, `exynos-pm-domains.c` with `samsung,exynos2100-pd`, and `ect_binary@90000000` reserved (`exynos2100-p3s.dts:273`). `drivers/devfreq` has nothing for Exynos 2100 beyond generic `exynos-bus.c`. So **nothing in our tree lowers MIF/INT from whatever the bootloader left** [I; not measured].

At 73 C the SoC is already above our 70 C passive trip, so CPU cooling may be active; at 99 % idle a CPU frequency cap buys little [I].

## B. Bluetooth (BCM4389 on UART)

| Item | Vendor value | Source |
|---|---|---|
| Node | `compatible = "samsung,bcm43xx"` (rfkill/LPM GPIO driver only) | FP3 4154; `F/drivers/bluetooth/bcm43xx.c` |
| BT_EN | gpm8-0 (output) | FP3 4144-4149, fixups 13157 |
| BT_WAKE | gpp14-0 (output) | FP3 4132-4139, 13158 |
| HOST_WAKE | gpa2-3 (EINT, pull-down) | FP3 4122-4126, 13086 |
| UART | serial port 1 = `uart@10840000`, IRQ SPI 0x215, FIFO 256, USI v2, RTS and tx_dat pinctrl states | `bcm43xx.c#L44` (`BT_UPORT 1`), FDT 11509; `/dev/ttySAC1` |
| Baud | 3000000 target | [libbt_vndcfg.txt](https://github.com/exy2100/android_device_samsung_universal2100-common/blob/lineage-23.2/bluetooth/libbt_vndcfg.txt) [V] |
| Firmware dir | `/vendor/firmware` (same file); `FW_PATCH_SETTLEMENT_DELAY_MS = 0` | same |
| LPO / 32 kHz | no clock property or clock call seen in the node or driver (grep) | [I] |

- **Delta to artifact 03:** our `exynos2100-p3s.dts:605-634` already has the GPIOs, `samsung,clkreq-on`, `uart-has-rtscts`, `brcm,bcm4349-bt`, `max-speed = 3000000`; config has `BT_HCIUART_BCM`, serdev, USI. [V]
- The `.hcd` name `bcm4389C1_semco.hcd` is from artifact 03. It is **not** listed in the LeDrew2017 vendor tree or exy2100 `proprietary-files.txt` (grep), so no new source for it. It should be inside stock `vendor` (UN1CA's `*_vendor.zip`; not downloaded). [V absence in those two lists]
- Hypothesis for "rfkill hci0 but no controller": `hci_register_dev` ran but setup failed (firmware/baud/timeout), or the chip reports a default BD address and the controller stays "unconfigured". [A] Check `dmesg | grep -i -e hci0 -e 'Bluetooth:' -e BCM`, `btmgmt info`, `btmgmt config`.

## C. Panel S6E3HAD

- Driver: `F/drivers/video/fbdev/exynos/panel/s6e3had/` (`s6e3had.c`, `s6e3had_unbound3_a3_s0_panel.h` = command and sequence tables, `..._dimming.h` = brightness, `s6e3had_aod.c`, `..._aod_panel.h`); legacy `dpu30/panels/panel-samsung-s6e3had.c`. [V] "unbound3" = p3 variant [I].
- Init order: `panel.h#L2196` (`init_cmdtbl`): 10 ms, level1/2 keys, DSC + PPS, level3 key, sleep out 0x11, 120 ms, ..., caset/paset, err_fg, charge pump, smooth dimming, ffc, brightness + fps, gamma update. TE on = `35 00`, display on = `29`. [V]
- TE: **gpg1-4** (FDT 1847-1857, `decon_0_te_on/off`, function 0xf). [V]
- DSIM (FP3 11068-11090): 4 lanes, hs clock 1462, DSC on, 2 slices, slice height 40; modes 1440x3200, 1080x2400, 720x1600. [V]
- Brightness: 256 UI steps + 306 HBM steps (`dimming.h#L23-L27`; `BRT()` presumably maps platform level x100 [I]); luminance table `lum_tbl` `dimming.h#L87`, from 2 to 1100 nits. HBM transition tables `panel.h#L480-L520`. [V]
- AOD: `s6e3had_aod.c` + self-mask/clock image headers. [V]

## D. Charging (located; key values)

- `F/drivers/battery/charger/pca9468_charger/pca9468_charger.c` (5723 lines) + `.h` + example `.dtsi`; `F/drivers/battery/common/sec_direct_charger.c` (979 lines); `charger/max77705_charger/`; PD in `F/drivers/usb/typec/maxim/max77705_pd.c`. [V]
- p3s DT (FP3 1326-1336): `pca9468@57`, input limit 2.55 A, charge current 6 A, itopoff 0.5 A, `ta-max-vol` 10.5 V, `ta-mode` 1, switching-frequency code 3. FP3 624: `sec-direct-charger` main=`max77705-charger`, direct=`pca9468-charger`, `dchg_min_current` 2000. [V]
- Step table (FP3 209-217): 3 steps, vfloat 4150/4290/4400 mV, iout 5540/5540/4510 mA, charge power 22000. [V] units [I]
- Thermal (FP3 87-96, 189-194): `chg_high_temp` 48.0 C, `dchg_high_temp` 100/100/56/56, NTC tables. [V] units (0.1 C) [I]; the array column meaning was not decoded.
- Header limits: TA max 9.8 V / 2.45 A, IIN cfg max 5 A (`pca9468_charger.h#L302-L341`). [V] The DT's 10.5 V differs from the header's 9.8 V; read the probe code before trusting either.

## E. Audio (located, sized)

- Amps: **two CS35L41 on I2C** at 0x40 (reset gpb1-0) and 0x41 (reset gpb1-3), IRQ on gpm16 (FP3 12229-12290, fixups 13064, 13242). [V] pin numbers decoded from fixup order [I]. Mainline has a `cs35l41` driver.
- `F/sound/soc/samsung/abox/`: **62 files, 1.57 MB**. Config: `SND_SOC_SAMSUNG_EXYNOS2100_CS35L41_I2C=m`. [V]
- Firmware: `calliope_sram.bin`, `calliope_dram.bin`, `calliope_sram_2.bin`, `calliope_dram_2.bin` (FDT 11967-12002), `calliope2.dt`, `usbout.bin`, `usbin.bin`, `txse1/2.bin`, `rxse.bin` (12628+), `abox_tplg.bin` (exy2100 proprietary-files). [V]
- Job size: large. omnipha reports the DSP clock path blocked by bootloader firmware (artifact 50).

## F. Located only [V paths]

| Part | Vendor driver / DT |
|---|---|
| Modem | `F/drivers/soc/samsung/cpif/`; `s5123ap` (FDT/FP3 `cpif`, FP3 4353) |
| Sensor hub | `F/drivers/sensorhub/brcm/`; DT `BCM4773@0` with `ssp-*` GPIOs: the hub is on the Broadcom GNSS chip, not CHUB [I] |
| Fingerprint | `F/drivers/fingerprint/qbt2000_*.c`; chip `QBT2608` (FP3 643) |
| Haptics | `F/drivers/vibrator/cs40l2x/`; `cirrus,cs40l25a@40` (FP3 837) |
| NFC | `F/drivers/nfc/pn547.c`; `pn547@2B`; `libsn100u_fw.so` |
| Cameras | `F/drivers/media/platform/exynos/camera/` (`is-v9_1_0` dtsi files) |
| Touch / pen | firmware `y792_p3.bin`, `w9020_p3_c*.bin` (FP3 1959, 2399) |

## 1. FlopKernel-Series

- **Base:** Linux 5.4.305 (`Makefile`), Android common-kernel layout, merges openela `linux-5.4.y`. [V] Which Samsung source drop it started from: **not determined** (`README.md` is the generic ACK text).
- **Changes relevant to heat** [V commit titles/diffs]: runtime CPU/GPU undervolt (`27200b8ad8`, default 1 % `83871cb713`); thermal offsets and `/proc/exynos_tmu/<zone>_offset` (`ba257f035e`, `3946f4ef44`, `0049935979`); MIF governor retune (`1a7af0fce0`, `a18430669f`); lower CPU frequencies exposed (`cff9674b3b`); hotplug thrash fix (`f8375d99b7`); ACPM redundant set_rate skip (`60dc32f09e`); "superfloppy" overclock (`5625afe846`); dpu30 changes are hibernation-race, BW-update skip (`3816fe85f4`, `dd8ebad8cd`) and DMA-BUF. No DP power change seen in the dpu30 log's last 12 commits.
- `flop_exynos2100_kernel-5.10` (branch `floppy-rebound`): newer base with `drivers/video`, `gpu`, `soc`, `battery`; DT tree shows `emstune/exynos2100` files. Not examined further.
- Rest of org: `floppy2100-ci` (CI builds), `flop_exynos2100-build_compendium` (build artifacts), `AnyKernel3-exynos2100` (flasher), `FloppyCompanion` (KernelSU WebUI toggling kernel features); `flop_s5e8825*`, `flop_s5e8855`, `flop_trinket-mi` and their AnyKernel/CI repos are other SoCs.

## 2. UN1CA

- The ROM builder is [salvogiangri/UN1CA](https://github.com/salvogiangri/UN1CA) ("custom firmware for Samsung Galaxy devices"), with `target/p3s/` and `platform/exynos2100/` (`patches/blobs`, camera, etc.). One UI ROM tooling; no kernel DT seen in those two folders [I, listing cut at 30 entries]. [V]
- Possible heat lead: `target/p3s/dvfs/siop_model.xml` in that repo; the name suggests Samsung's userspace thermal (SIOP) model. Not opened. [V path, content A]
- `UN1CA/kernel_samsung_exynos2100`: Android downstream kernel, fork of `xfwdrev/android_kernel_samsung_ex2100`, branch `rebased-11`, pushed 2026-11-16. Contents not compared with Flop. [V]
- `UN1CA/proprietary_vendor_samsung_exynos2100`: the branch holds only version pointer files and `lpunpack`; **releases** (e.g. `G998BXXSJHZC2_XEO_OXM`) carry Samsung's BL, CP, `*_vendor.zip`, `*_kernel.tar`, patched vbmeta, `P3S_EUR_OPENX.pit`. [V names; nothing downloaded] These are proprietary Samsung binaries; only names are used here.
- Other org repos (a34x, a53x, sm7125/7325/8250, MediaTek, AOSP externals, recovery): other devices or ROM tooling.

## 3. Topic and name search

`gh search repos --topic exynos2100` (5) and by name. Kind: **M** = mainline / non-Android, **A** = Android kernel downstream, **R** = ROM / device-tree / blobs tooling. Descriptions only unless noted.

| Repo | Kind | Note |
|---|---|---|
| omnipha/linux-samsung-s21-exynos2100 | M | our base, 7.3 for p3s (50, 57) |
| papadopouloskyriakos/unboundsrv | M | p3s headless Ubuntu on mainline (01, 50) |
| maxxponyata-sys/exynos2100-acpm | M | ACPM patch for 7.4-rc2 (gs101 layout), tested on o1s |
| maxxponyata-sys/exynos2100-pinctrl | M | pin bank patch from vendor DT, o1s |
| maxxponyata-sys/exynos2100-usb-phy | M | USB31DRD PHY patch, o1s, HS gadget |
| maxxponyata-sys/exynos2100-o1s-dts | M | SoC + o1s mainline DT patches |
| EDK2-ports/edk2-exynos2100 | M | README stub only |
| idklelpigeon/AstolfoEFI | M | Mu-Silicium UEFI (02) |
| rustmabasov1-cloud/NOVA-Kernel-Exynos2100-6.12-source | A | one experimental ChipID patch for ACK 6.12 |
| sailinggalaxians/kernel-samsung-exynos2100 | A | Ubuntu Touch kernel (Android tree) |
| linux-on-exynos2100/android_kernel_samsung_exynos2100 | A | downstream kernel, 2023 |
| linux-on-exynos2100/android_kernel_samsung_exynos2100-r9s | A | S21 FE downstream kernel, 2023 |
| linux-on-exynos2100/android_kernel_samsung_exynos2100-t2s | A | S21+ downstream kernel, 2024 |
| linux-on-exynos2100/samsung-exynos2100-r9s | A | Halium-style port packaging (`deviceinfo`, `vendor-ramdisk-overlay`): runs on the Android kernel [I from file list] |
| billytandi/s21plus-coloros17-mods | R | KernelSU mods; userspace reverse-engineering docs |
| billytandi/coloros17-galaxy-s21-plus | R | ColorOS 17 ROM for S21+ |
| Macktherealonereally/galaxy-s21-exynos-lineageos-fixes | R | VoLTE/eSIM/NFC/WPA3 fix notes, o1s |
| henr1kas/Valhall | A | Mali Valhall kbase driver |
| prorooter007/Mali-Valhall-GPU-Drivers | A | Mali kbase driver |
| FlopKernel-Series/flop_exynos2100_kernel | A | section 1 |
| FlopKernel-Series/flop_exynos2100_kernel-5.10 | A | 5.10 edition |
| FlopKernel-Series/flop_exynos2100-build_compendium | A | build artifacts |
| FlopKernel-Series/AnyKernel3-exynos2100 | R | flasher zip |
| xfwdrev/android_kernel_samsung_ex2100 | A | "upstreamed" vendor kernel (35 stars) |
| xfwdrev/android_device_samsung_exynos2100 | R | device tree for ROM builds |
| xfwdrev/android_device_samsung_exynos2100_ofox | R | OrangeFox recovery tree |
| haridhayal11/android_kernel_samsung_exynos2100 | A | downstream kernel |
| haridhayal11/exynos2100_gsi | R | GSI |
| mzakharo/android_kernel_samsung_exynos2100 | A | S21 Ultra source, 2021 (01) |
| prorooter007/android_kernel_samsung_exynos2100 | A | S21 FE rebased on ACK |
| prorooter007/Lightning_android_kernel_samsung_exynos2100 | A | S21 FE custom kernel |
| GoRhanHee/android_kernel_samsung_exynos2100_o1s | A | Korean S21 |
| chiemelamaurice8/exynos2100-kernel | A | S21 Ultra kernel |
| LeDrew2017/android_kernel_samsung_universal2100 | A | universal S21 kernel |
| LeDrew2017/proprietary_vendor_samsung_universal2100-common | R | vendor blob list; sensorhub, ABOX helper libs, NFC conf; no `.hcd` |
| nv2500/daubfy_proprietary_vendor_samsung_exynos2100 | R | vendor blobs, not opened |
| nv2500/daubfy-android_device_samsung_exynos2100 | R | device tree |
| UN1CA/proprietary_vendor_samsung_exynos2100 | R | section 2 |
| yourapril01/rendang_exynos2100_kernel | A | custom kernel |
| anuragpindoriya/android_kernel_samsung_exynos2100 | A | kernel copy |
| oberdfr/kernel_samsung_exynos2100-5.10 | A | 5.10 kernel |
| huhuhuhuhuhuhuuh/Kernel_Exynos2100_KSU | A | KernelSU kernel |
| Nico170420/android_kernel_samsung_exynos2100 | A | kernel copy |
| Umeaboy/android_kernel_samsung_exynos2100 | A | S21 kernel |
| Umeaboy/android_device_samsung_exynos2100-common | R | device tree |
| gmh5225/android_kernel_samsung_exynos2100 | A | AQUA kernel, S21 FE |
| dekukamikix/android_kernel_samsung_exynos2100-ultra | A | Samsung OSS push, 2021 |
| Secondarian/android_kernel_samsung_exynos2100 | A | kernel copy |
| Flopster101/android_kernel_samsung_exynos2100 | A | Flop author's earlier tree |
| Flopster101/recovery_device_samsung_exynos2100-kernel | R | recovery kernel prebuilts |
| khiconjk/ChicletKernel-UPSTREAM-v6.5_o1s_KSUN_SUSFS_OFFICIAL-rebuild | A | custom o1s kernel |
| Android-Artisan/android_device_samsung_exynos2100 | R | device tree |
| TQMatvey/pixel-experience-exynos2100 | R | ROM |
| SkiedDevelopment/exynos2100_pixelos_releases | R | ROM releases |
| Exynos-2100/local_manifests | R | ROM build manifest |
| (masked name, 2022) | ? | name unreadable in the tool output; skipped |

## 4. Top 5 next steps (heat first)

Every "read-only" check below is a sysfs/debugfs read. Reading clock or PMU debugfs on Exynos can fault if a block is gated: watchdog armed, `sync` first, and never dump whole regmap registers files [A].

| # | Step | Sources | Effort | Read-only check first |
|---|---|---|---|---|
| 1 | **Find out what MIF/INT/DISP run at, then lower them** (extends artifact 58). Stock: MIF 421-3172, INT 80-800; with DP floor MIF 1352 and INT 200-400; panel WQHD floor MIF 546. Route: ACPM DVFS ids `0xb040000`/`0xb040001` (channel 1) via `clk-acpm`, DISP via `dfs_id 0xb040007`/CMU, fixed rate first, devfreq later. Never below the DP floor while DP scans out [mainline route A] | `bts.c#L610-L1012`, `exynos-devfreq.c`, SDT 19326-19410, `cal-if/exynos2100/` | medium-large (memory DVFS can hang) | `grep -iE 'mif|int|disp|bus|acpm' /sys/kernel/debug/clk/clk_summary`; `ls /sys/class/devfreq` |
| 2 | **Recover the real thermal and DVFS policy from ECT** (parse the reserved `0x90000000` block, size 0x3a000, FDT 8968), then set CPU/GPU trips and frequency caps to stock values (GPU cooling already exists) | `F/drivers/soc/samsung/ect_parser.c`, `exynos_tmu_v2.c#L2304-L2500` | small-medium (read-only parser module) | `grep . /sys/class/thermal/thermal_zone*/{type,temp,trip_point_*_temp}`; `grep . /sys/class/thermal/cooling_device*/{type,cur_state,max_state}` |
| 3 | **Check that unused power domains and the GPU are really off.** Vendor boots only dpuf0/1 on; GPU off after 50 ms idle | FDT 3000-3292, SDT 3470; our `exynos-pm-domains.c` | small-medium | `cat /sys/kernel/debug/pm_genpd/pm_genpd_summary`; `grep . /sys/bus/platform/devices/18500000.*/power/runtime_status` (path per our DT [A]) |
| 4 | **Turn the phone panel path off when DP is the only display** (DECON0/DSIM/panel off, then dpuf/dpub clocks as low as DP allows). Artifact 58: our `simpledrm` leaves the DECON0 TE trigger unmasked, so the panel likely scans even while you use the monitor [V code, I effect]. Vendor hibernates DSI but keeps DP fully awake, so do not expect SICD | `bts.c#L1081-L1100`, `displayport_drv.c#L2760`, panel `sleep_in` | medium (depends on panel KMS, artifact 52) | compare temperature after 10 min: panel on vs blanked, DP attached; also DP unplugged, to size the DP share |
| 5 | **Bluetooth: diagnose, not port** (not heat). DT already matches vendor | section B | small | `dmesg | grep -iE 'hci|bcm'`; `btmgmt config`; `ls -l /lib/firmware/brcm/BCM*` |

Cluster-off (`cpd_*`) via the PMU handshake is a later idle step after artifact 42 is proven; SICD/DSUPD will not help while DP is on.

## 5. Gaps

- Nothing was run; ECT contents, live clock rates and power-domain states are unknown.
- Checked against the stock DTB: devfreq `freq_info`/`boot_info`/`dfs_id`, MIF `target_load`, thermal trips, GPU min/max/delay. Stock also has exactly two `pd-boot-on` domains (SDT 3085, 3098). **Not** checked against stock: cpupm node contents, CPU freq tables, p3s overlay values (B to E come from Flop's p3s DT).
- The recursive tree listing of Flop was truncated; presence claims are positive hits only.
- Not examined: UN1CA kernel contents, Flop 5.10 sources, Macktherealonereally notes body, DP DECON hibernation source file, charger state machine code.
