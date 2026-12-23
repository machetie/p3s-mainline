# SM-G998B (p3s) peripherals: parts, drivers, firmware

Researched 2026-12-22 (read-only, web and GitHub). Nothing was tested on hardware by this research.

## Headline: a mainline p3s port already exists

- [omnipha/linux-samsung-s21-exynos2100](https://github.com/omnipha/linux-samsung-s21-exynos2100): Linux 7.3 tree for SM-G998B, created 2026-12-05, last push 2026-12-21. Base credited to [maxxponyata-sys/linux-o1s](https://github.com/maxxponyata-sys/linux-o1s) (last push 2026-11-14).
- Its [STATUS.md](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/Documentation/p3s/STATUS.md) reports working: UFS, USB gadget, battery/charger/USB-C sink, 1440x3200@60 via simpledrm, backlight, touch, Panfrost (opt-in), Wi-Fi, Bluetooth, RTC, light sensor. Not working: audio, suspend, CPUFreq, haptics, fingerprint, camera, modem, GPS, NFC, native DECON/DSIM.
- These are **project claims**: agent-written, one test unit, self-reported measurements.

## Evidence tiers and links

- **STOCK**: Samsung-derived source, [exy2100/android_kernel_samsung_universal2100](https://github.com/exy2100/android_kernel_samsung_universal2100) (LineageOS branch `lineage-23.2`, pushed 2026-07-21). It is a community fork of Samsung source, not Samsung's own release.
  - Config: [p3s.config](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/configs/samsung/p3s.config), [exynos2100.config](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/configs/samsung/exynos2100.config). p3s.config overrides the common file (common selects S6E3HAB and no PCA9468; p3s selects S6E3HAD and PCA9468).
  - DT: [p3s_eur_openx_w01_r22.dts](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/boot/dts/samsung/p3s/p3s_eur_openx_w01_r22.dts) ("r22" below; line numbers refer to it). Your unit's board revision may differ.
- **PROJECT**: claim from omnipha or [t2s-mainline-linux](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux) (pushed 2026-12-18).
- **UNVERIFIED**: not checked.

Difficulty labels: **drop-in / needs DT only / needs driver work / no known path**.

### What differs from S21+ t2s (STOCK)
Diffing the r22 `compatible` strings and Samsung's `p3sxxx`/`t2sxxx` defconfigs ([mzakharo, branch 3AUDA](https://github.com/mzakharo/android_kernel_samsung_exynos2100/tree/3AUDA/arch/arm64/configs), 2021-07-12) gives this delta: panel S6E3HAD (vs S6E3FAB), Wi-Fi/BT BCM4389 (vs BCM4375), Wacom W9020, VL53L5 laser AF, cameras GH1/HM1/HM3 (vs 2LD/GW2) with rear3/rear4 EEPROMs; t2s alone has panel POC/GM2 flash options. Touch firmware differs by name (`y792_p3` vs t2). UWB, NFC, sensor hub, audio amps, haptics, PMICs and DP wiring show no difference in this comparison.

## Ranking for Arch Linux ARM + niri

| Order | Item | State | Difficulty |
|---|---|---|---|
| 1 | Display/KMS | simpledrm at 1440x3200@60 (PROJECT); no native driver | simpledrm: needs DT only. Native KMS: needs driver work (large) |
| 2 | GPU | Panfrost works with kernel patch + Mesa patch (PROJECT) | needs driver work (small, patches exist) |
| 3 | Touch | S6SY792, working (PROJECT) | needs driver work (small) |
| 4 | Wi-Fi | BCM4389, working with out-of-tree brcmfmac changes (PROJECT) | needs driver work (patches exist) |
| 5 | USB-C DP out | wiring identical to t2s | needs driver work (large); UDL fallback |
| later | BT, audio, sensors, pen, modem, rest | see below | |

## 1. Display (panel DDIC: S6E3HAD)

- STOCK: `CONFIG_EXYNOS_DECON_LCD_S6E3HAD=m` in p3s.config. Driver: [drivers/video/fbdev/exynos/panel/s6e3had/](https://github.com/exy2100/android_kernel_samsung_universal2100/tree/lineage-23.2/drivers/video/fbdev/exynos/panel/s6e3had) (panel "unbound3_a3_s0").
- STOCK: r22:9082 `s6e3had_ddi`: `dsc_en=1`, `dsc_cnt=2` (two encoders), `dsc_slice_num=2`, `dsc_slice_h=40` lines, DSC width 720 at WQHD+ (r22:9097-9109). All three resolution modes have DSC enabled (`mres_dsc_en = 1 1 1`), so DSC is needed for any reprogramming of the link.
- PROJECT: 1440x3200@60, 4 lanes ([status-details.md](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/Documentation/p3s/status-details.md)).
- Mainline: no s6e3had in `drivers/gpu/drm/panel/` (checked listing; closest names s6e3ha2, s6e3ha8, different chips). `drivers/gpu/drm/exynos/` has only exynos5433 and exynos7 DECON; `samsung-dsim.c` contains no "dsc" or "exynos2100".
- How other ports avoid DSC: keep the bootloader's DECON/DSIM/DSC setup. omnipha uses simpledrm plus its own `exynos_dsim_bl` backlight driver (DCS over DSIM0). t2s wrote its own scanout driver for 1080x2400 ([PROJECT_STATUS](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/PROJECT_STATUS.md)); it cannot be assumed to fit the DSC WQHD+ path.
- No mainline Exynos DSC handling in DECON/DSIM was found. Native KMS needs DECON + DSIM + DSC + panel driver.
- linux-mdss-dsi-panel-driver-generator (Qualcomm DT input), postmarketOS, S20/S22/Note20 Ultra panel ports: not searched in depth, nothing surfaced. UNVERIFIED.
- Firmware: none for the DDIC; init tables are in the stock kernel driver.
- Difficulty: simpledrm needs DT only; native KMS needs driver work.
- niri note: niri has explicit handling for display-only DRM devices with no render node ([tty.rs](https://github.com/niri-wm/niri/blob/main/src/backend/tty.rs), "Can be None for display-only devices such as DisplayLink"). The render device can be forced with `debug { render-drm-device "/dev/dri/renderD128" }`. **niri on simpledrm + Panfrost is untested** (omnipha runs its own compositor, `keel`, this way). simpledrm gives no real vblank and no 120 Hz; expect compromised smoothness (UNVERIFIED).

## 2. GPU (Mali-G78 MP14, ID 0x9202)

- Driver: **Panfrost** (Valhall v9, job manager). Panthor is for CSF parts (v10+) and does not apply.
- **Mainline kernel does not have G78**: the model list in [panfrost_gpu.c](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/panfrost/panfrost_gpu.c) has g57 and g68, no G78 entry. omnipha adds `GPU_MODEL(g78, 0x9002, ...)` in its [panfrost_gpu.c](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/drivers/gpu/drm/panfrost/panfrost_gpu.c). t2s also reports a kernel cache-flush fix for G78 ([S21_Exynos2100.md](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/S21_Exynos2100.md), 11.28-11.30), with a residual ~1% failure noted at one stage.
- **Upstream Mesa does not have 0x9202**: [pan_model.c](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/panfrost/model/pan_model.c) (a mirror) has (9,2,4) G68, using G78 counter set, and no (9,2,2). [Mesa docs](https://docs.mesa3d.org/drivers/panfrost.html) do not list G78. Stock Arch Linux ARM Mesa will therefore not accelerate it; a patched package is needed.
- Patches: [t2s mesa/patch_mesa_g78.py](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/mesa/README.md) (against Mesa 26.2.4; tilebuffer values copied from G57, unverified), [omnipha p3s-rescue/mesa](https://github.com/omnipha/linux-samsung-s21-exynos2100/tree/main/p3s-rescue/mesa) (Debian Mesa 25.0.7+g78). Also a gs101 G78 packaging PR for Mesa 26.2.4: [derekross/omarchy-mobile#8](https://github.com/derekross/omarchy-mobile/pull/8) (seen in search result only).
- **Does it meet niri/Smithay's GLES needs? Yes, with the patches.** Smithay's GlesRenderer accepts GLES 2.0 and uses GLES 3.0 for optimised paths ([gles/mod.rs](https://github.com/Smithay/smithay/blob/master/src/backend/renderer/gles/mod.rs)). PROJECT reports GLES 3.1 on this exact GPU (Mesa 25.0.7, p3s; Mesa 26.2.4, t2s), 30 min soak with 0 faults on p3s. niri itself has not been run on it (UNVERIFIED). niri rejects software renderers, so the patch is mandatory.
- Vulkan: panvk does not accept G78 (claimed in the downstream PR found by search; Mesa docs list no v9 Vulkan). niri does not need it.
- Limits: GPU devfreq only 82-130 MHz on p3s (PROJECT, STATUS.md), so performance is far below the hardware's; no CPUFreq on p3s either.
- Kernel G78 prior art on Pixel 6: [derekross/linux-omarchy-mobile#3](https://github.com/derekross/linux-omarchy-mobile/pull/3).
- Firmware: none (Valhall JM needs no GPU firmware).
- Difficulty: needs driver work (patches exist).

## 3. Touch and S Pen

### Touch: Samsung S6SY792
- STOCK: `CONFIG_TOUCHSCREEN_SLSI=m`; r22:1553 `slsi,slsi_ts`, r22:1562 `sec,firmware_name = "y792_p3.bin"`. Not STM FTS and not zinitix.
- PROJECT: `slsi,slsi_ts`/`samsung,s6sy792` at I2C 0x48 on hsi2c_8, IRQ gpa1-0, rails from S2DOS05; finger input confirmed ([p3s DTS](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts)).
- Mainline: [s6sy761.c](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/s6sy761.c) (only `samsung,s6sy761` listed; p3s reports devid 0x3792). Whether unmodified mainline binds and works is UNVERIFIED; take omnipha's.
- Firmware: none needed to run (IC keeps it); stock update blob `y792_p3.bin`, also in [FlopKernel build/vboot/vendor/firmware](https://github.com/FlopKernel-Series/flop_exynos2100_kernel/tree/floppy-main/build/vboot/vendor/firmware) (on phone: vendor firmware).
- Difficulty: needs driver work (small; omnipha's).

### S Pen: Wacom W9020
- STOCK: `CONFIG_EPEN_WACOM_W9020=m`; r22:1861-1885: `wacom@56`, `wacom,w90xx`, ic_type 0x233c, IRQ gpa2-4, fwe gpm25-0, AVDD from an S2MPS LDO.
- Vendor driver: [drivers/input/wacom](https://github.com/exy2100/android_kernel_samsung_universal2100/tree/lineage-23.2/drivers/input/wacom).
- Mainline: [wacom_i2c.c](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/wacom_i2c.c) is a generic EMR I2C driver; it has no Samsung w90xx binding and protocol compatibility is UNVERIFIED (likely not as-is).
- Not wired up in either mainline port as far as seen.
- Firmware: `w9020_p3_c0.bin` ... `c3.bin` (r22:1881); also present in [FlopKernel build/vboot/vendor/firmware](https://github.com/FlopKernel-Series/flop_exynos2100_kernel/tree/floppy-main/build/vboot/vendor/firmware) (pushed 2026-11-22). On phone: vendor firmware.
- Difficulty: needs driver work (port vendor or extend wacom_i2c). Searches for a mainline w9020/w90xx port found nothing.

## 4. Wi-Fi and Bluetooth: Broadcom BCM4389

- STOCK: `CONFIG_BCM4389=m`, `CONFIG_BCMDHD_PCIE=y` (p3s.config). PROJECT: PCIe `14e4:4441`, chip 0x4389.
- **Mainline brcmfmac: no 4389** (no ID in `brcm_hw_ids.h`; mainline stops at 4387 among these). [Asahi branch](https://github.com/AsahiLinux/linux/blob/asahi/drivers/net/wireless/broadcom/brcm80211/include/brcm_hw_ids.h) adds 4388, also no 4389. One web search found no lore series for 4389; lore itself was not queried.
- **Best**: omnipha's brcmfmac (adds 0x4389/0x4441, firmware `brcmfmac4389-pcie`, IPC host_cap, WLBP power, OTP) in [pcie.c](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c), plus [P2P skip patch](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/docs/brcmfmac-bcm4389-skip-p2pdev.patch). Reports WPA2, DHCP, reconnect. P2P disabled; Wi-Fi 6E / 6 GHz not reported (UNVERIFIED).
- Fallback: bcmdhd for Pixel 6/7, [GrapheneOS-Archive/kernel_google-modules_wlan_bcmdhd_bcm4389](https://github.com/GrapheneOS-Archive/kernel_google-modules_wlan_bcmdhd_bcm4389) (archived, last push 2026-08-29). Stock p3s source also uses bcmdhd.
- Independent prior art: [derekross/linux-omarchy-mobile](https://github.com/derekross/linux-omarchy-mobile) (Pixel 7 Pro reference, pushed 2026-12-21) also adds 0x4389/0x4441 to brcmfmac ([brcm_hw_ids.h](https://github.com/derekross/linux-omarchy-mobile/blob/omamobile/drivers/net/wireless/broadcom/brcm80211/include/brcm_hw_ids.h)). Compare its `pcie.c` with omnipha's. Whether Wi-Fi works there was not verified (its Pixel 6a fragment is disabled). No Galaxy S22 port was searched.
- Firmware (PROJECT, [firmware README](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/p3s-rescue/firmware/README.md)), from stock `vendor.img` of G998BXXSJHZC2, into `/lib/firmware/brcm/`:
  - `bcmdhd_sta.bin_c0` or `_c1` -> `brcmfmac4389-pcie.bin`
  - `bcmdhd_clm.blob` -> `brcmfmac4389-pcie.clm_blob`
  - `nvram.txt_ES32_semco_c0` / `nvram.txt_ES40_semco_c1` (or Murata `nvram.txt_1wk_*`) -> `brcmfmac4389-pcie.txt`
  - The hashes on omnipha's working unit (`234e3abe...`, `bb111969...`, status-details #213) are **`bcmdhd_sta.bin_c1` + `nvram.txt_ES40_semco_c1`**, not the README's default c0 row.
  - Stepping and module vendor vary by unit. Exact directory in vendor partition (likely `/vendor/etc/wifi/`) UNVERIFIED. Not in linux-firmware (PROJECT).
- **Bluetooth**: BCM4389C1 on UART, so mainline `hci_bcm` (not `hci_bcm4377`, which is PCIe). DT `brcm,bcm4349-bt` (present in mainline hci_bcm), GPIOs gpp14-0 / gpa2-3 / gpm8-0, needs `samsung,clkreq-on` on the UART USI. Patchram `bcm4389C1_semco.hcd` -> `BCM.samsung,p3s.hcd`, with an 11-byte pre-minidriver header removed (PROJECT). hci0 up, scan works; pairing and A2DP unproven on p3s.
- Difficulty: Wi-Fi needs driver work (patches exist); BT needs DT only (plus whatever Exynos UART/clock support the tree needs).

## 5. USB-C external display (DisplayPort alt mode)

### Wiring: same as t2s (STOCK)
| Item | p3s r22 | t2s r22 |
|---|---|---|
| `dp,aux_sw_oe` | gpp13-3 (line 10125) | gpp13-3 (5213) |
| `dp,sbu_sw_sel` | gpp12-0 (10126) | gpp12-0 (5214) |
| `dp,usb_con_sel` | gpm17-0 (10127) | gpm17-0 (5215) |
| `dp,dex_fhd_support` | yes | yes |
| MAX77705 `fw_product_id` | 0x03 (1382) | 0x03 (1388) |

- Controller: `displayport@10AB0000`, `samsung,exynos-displayport`, PHY window 0x10AE0000 ([exynos2100-dpu.dtsi:674](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/boot/dts/exynos/vendor/exynos2100-dpu.dtsi)); shared SoC file.
- Alt mode: MAX77705 PDIC (`CONFIG_MAXIM_CCIC_ALTERNATE_MODE=y`, `CONFIG_EXYNOS_DISPLAYPORT=y`).
- **No redriver/retimer** (no PTN36502 / PS5169 in either overlay, config grep or driver file names). Absence in search results, not a schematic.

### Drivers and prior art
- **Closest: t2s** [DP_OUT.md](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/DP_OUT.md) and [kernel/drivers/dp-out](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/main/kernel/drivers/dp-out). PROJECT: PD contract + DP alt-mode entry, AUX, HBR2 x2 link, full-screen picture, DRM connector, live flips. Still broken/parked: vblank handling, hang when making DP primary, lag (software rendering), link-training retries. It depends on t2s's own scanout driver. Because wiring matches, it is the porting base.
- omnipha: has `max77705_typec.c` (not in mainline) with no altmode/DisplayPort references; no DP support.
- Vendor: [dpu30/displayport_drv.c](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/drivers/video/fbdev/exynos/dpu30/displayport_drv.c), `cal_2100` register sequences, `drivers/usb/typec/maxim/max77705_alternate.c`.
- gs101/Pixel: downstream Samsung DRM DP driver `exynos_drm_dp.c`, e.g. [kerneltoast/android_kernel_google_tensynos](https://github.com/kerneltoast/android_kernel_google_tensynos) under `google-modules/display/samsung/` (found by code search). Newer register generations (s5e8825, s5e8535) also have it. Reuse on 2100 UNVERIFIED.
- Mainline: nothing usable found. `exynos_dp.c` is the old Analogix eDP block; no Exynos 2100 DP or DP alt-mode combo PHY. One search found no Exynos/gs101 DP lore series (MediaTek only); not exhaustive.

### Fallback: USB display adapters
- DisplayLink DL-1x5/1x0/1x0-class USB 2.0: mainline [udl](https://github.com/torvalds/linux/tree/master/drivers/gpu/drm/udl). DP_OUT.md "Shortcut available now" (December 2026 doc) offers UDL with a USB host role flip, and its 2026-12-08 note calls UDL the working external path (PROJECT).
- DL3+/USB 3 adapters: [DisplayLink/evdi](https://github.com/DisplayLink/evdi) (pushed 2026-12-04) plus DisplayLink's proprietary userspace daemon; ARM64 packaging on Arch Linux ARM UNVERIFIED.
- niri handles display-only devices (see section 1).
- **Blocker on p3s: USB host enumeration is not proven.** omnipha: role switch works, device enumeration still open; the t2s notes dated October 2026 report `-71` errors (and DP_OUT.md on 2026-12-08 saw `-71` on a dock), which conflicts with the UDL claim; treat t2s host mode as partial. p3s USB is wired USB 2.0 only in that DT. Fix this first.

Difficulty: native DP needs driver work (large, prior art exists); UDL is drop-in once USB host works.

## 6. Ultra-specific and other parts

| Part | STOCK evidence | Mainline / out-of-tree | Firmware | Difficulty |
|---|---|---|---|---|
| UWB NXP SR100 (also on t2s) | `UWB_SR100=y`; r22:1672 `nxp,sr100` on SPI (irq gpa2-2, ce gpp13-2) | No mainline driver seen (UNVERIFIED). Vendor [drivers/uwb/sr100.c](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/drivers/uwb/sr100.c) | Vendor userspace/firmware, location UNVERIFIED | needs driver work; userspace: no known path |
| Fuel gauge / charger | MAX77705 (same family as t2s); **plus direct charger NXP PCA9468** (`nxp,pca9468`, r22:1095) | Mainline `max77705_charger.c`, `max17042_battery.c`; no pca9468 in mainline power/supply. omnipha reports battery/charger working | none | basic: needs DT only; fast charging: needs driver work |
| Wireless charger | `idt,mfc-charger` (r22:1758) | UNVERIFIED | vendor | needs driver work |
| Haptics CS40L25A | `CS40L2X`; r22:716 `cirrus,cs40l25a` | Mainline has `cs40l50-vibra` only; omnipha: none. t2s has a haptics config ([t2s-haptics.fragment](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/kernel/config/t2s-haptics.fragment)) | `cs40l25a*.wmfw/.bin` | needs driver work (t2s prior art) |
| Speaker amps | **Two** CS35L41 (r22:10015, `cirrus,cs35l41`; `cs35l41_r`, `cs35l41_l`), same as t2s | Mainline `cs35l41`. omnipha DT writes `cirrus,cs35l40` (naming drift from stock). Probe only; no sound card | Cirrus tuning from stock; ABOX below | no known path until ABOX works |
| Laser AF | `SENSORS_VL53L5` (multizone), `p3_vl53l5.bin` | Mainline has vl53l0x/l1x only | `p3_vl53l5.bin`, `p3_00_generic_xtalk_shape.bin` (in FlopKernel tree) | needs driver work |
| Fingerprint (ultrasonic) | `QBT2000`; r22:560 `qcom,qbt2000` (omnipha: QBT2608) | No mainline. Vendor driver; t2s has a port in `kernel/drivers/fingerprint` (needs TEE/userspace) | TEE trustlet, proprietary | no known path for real use |
| Cameras | HM3, HM1, IMX563, 3J1, GH1 (`CAMERA_CIS_*`) | None of these in mainline `drivers/media/i2c`; no ISP/CSI support | vendor | no known path |
| Light / SAR | `ams,tsl2510` (r22:1816), SX9364 | omnipha: TSL2510 works (mainline status UNVERIFIED) | none | needs driver work |
| Flash / sub-PMICs | S2MPB02, S2MPS23/24, S2DOS05 | out-of-tree | none | needs driver work |

## 7. Shared with t2s: better or additional prior art

| Item | Finding | Firmware | Difficulty |
|---|---|---|---|
| Modem (Shannon S5123) | t2s repo [kernel/cpif-p3s](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/main/kernel/cpif-p3s): out-of-tree vendor cpif with `p3s_*` board files; its README says hardware findings, but [docs/MODEM.md](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/MODEM.md) (2026-12-17) is an older survey saying nothing was written to the CP yet. Userspace: [PhialsBasement/s21-modem](https://github.com/PhialsBasement/s21-modem) (p3s, downstream kernel). Mobile data/calls on mainline UNVERIFIED | `radio` partition; NV in `cpefs` | needs driver work |
| Sensor hub | STOCK `ssp,BCM4773` (r22:1482; same string in t2s r22:1488). This is a driver binding name; the actual chip (BCM4773 vs BCM47755) is UNVERIFIED. IMU, compass, baro, proximity sit behind it | SSP/BBD blobs, vendor | no known path |
| GPS | Behind BCM4773; stock `gpsd`, `gps.default.so` ([vendor tree](https://github.com/Exy2100-LOS/android_vendor_samsung_universal2100-common)) | proprietary | no known path |
| ABOX audio | t2s [abox2100 driver](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/main/kernel/drivers/abox2100): DSP graph-start fault, onboard audio parked; BT A2DP works. omnipha: blocked by DSP clock path in bootloader firmware. No better upstream found | `abox_tplg.bin`, `calliope_*.bin` in `/vendor/firmware` | no working path yet |
| NFC NXP SN100U | STOCK common config `NFC_FEATURE_SN100U`, DT `pn547` (r22:2076; t2s r22:1996). Same strings as t2s; actual chip (SN100U vs SN110U) UNVERIFIED | `libsn100u_fw.so` (vendor lib64) | needs driver work (mainline nxp-nci suitability UNVERIFIED) |

## Gaps

- Searches that returned nothing useful: mainline/postmarketOS s6e3had driver, mainline Wacom w9020, `sr1xx` UWB driver, mainline Shannon cpif, BCM47755 GNSS on Linux, third p3s tree `linux-samsung-p3s` (name search returned only omnipha).
- Recursive GitHub tree listings of the large kernel repos were truncated; `drivers/` paths cited here were present, but absence of a file is weaker evidence.
- No teardown evidence was used: searched snippets did not name these parts.
- Stock evidence comes from a community fork and one overlay revision (r22). Check the live `/sys/firmware/fdt` and `dtbo` of your unit.
- Not queried: lore.kernel.org and freedesktop archives directly, postmarketOS wiki, S20/S22/Note20 Ultra ports, sensor-hub ports for Pixel, full cs35l41/nxp-nci mainline compatibility.
- Firmware paths marked UNVERIFIED should be confirmed with `adb shell ls` on the stock phone before flashing anything. Back up vendor firmware first.

## Could not access

- https://github.com/GrapheneOS/kernel_google-modules_display (HTTP 404 via API; the repository name was a guess). Hoped for: the Pixel Samsung DRM DisplayPort driver. A copy was found in kerneltoast/android_kernel_google_tensynos instead.

No other page or repository returned a login wall, 403, captcha or block. (The 404 for `drivers/usb/typec/max77705_typec.c` in torvalds/linux means the file is not in mainline.)
