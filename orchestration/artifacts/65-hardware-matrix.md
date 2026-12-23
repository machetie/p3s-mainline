# 65. SM-G998B (p3s): master hardware status matrix and roadmap

2026-12-23. Read-only research. The phone was not touched, nothing was built.

## Sources and labels

- **[V]** verified here (file, command or link). **[I]** inferred. **[A]** assumed. **[N]** taken from our notes or the
  task brief, not re-checked.
- **VDT:L** = line L of the stock HZC2 device tree: the base DTB from `stock/HZC2-XSA/vendor_boot.img` (artifact 31) plus
  overlay 7 of `stock/HZC2-XSA/dtbo.img` (`dtbo-hw_rev` 0x16..0x20). Line numbers are of the `dtc` output. Rebuild:
  split `dtbo.img` by its table header, `fdtoverlay -i 0.dtb -o merged.dtb o07.dtbo`, `dtc -I dtb -O dts`.
  **That our unit is in rev 0x16..0x20 is [A]** (omnipha defaults to 0x16). Check the live `/sys/firmware/fdt` or the
  boot cmdline before using any GPIO or voltage.
- **T/** = `src/wt-merged6` (uncommitted; artifact 61 wrote it as not yet booted, the lead's status shows its DSI-1
  behaviour). **DTS** = `T/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts`. **cfg** = `build/v103-merged6-hs/.config` on
  the build host.
- **F/** = [FlopKernel](https://github.com/FlopKernel-Series/flop_exynos2100_kernel/tree/dc17ad08a8) (Android 5.4).
  Config symbols: [exy2100 p3s.config and exynos2100.config](https://github.com/exy2100/android_kernel_samsung_universal2100/tree/lineage-23.2/arch/arm64/configs/samsung).
- "Mainline" = present or absent in `T/` (7.3) by grep of `drivers/`, `sound/`, bindings; camera, charger, NFC and input
  directories also listed on torvalds/linux master. Out-of-tree hits come from one code search per chip; they were not
  read or tested, and postmarketOS and linux-perpetua were not searched separately.

Classes: **A** DT/config only, **B** small driver work or port, **C** large subsystem port, **D** not realistically
possible, **-** done or not applicable.

## Two facts that shape the plan

1. **Few items are "DT only"** [V]. Our dtsi has only `hsi2c_1/2/6/8/19` and `serial_1`: **no SPI and no ADC node**. The
   clock header has USI gates for PERIC0 USI00-05, PERIC1 UART_BT and PERIC2 USI09_I2C, and no CMGP clocks. By the
   address stride of the existing nodes, the PERIC0 gates probably also cover 0x10550000 (haptics), 0x10580000
   (wireless), 0x105E0000 (S Pen) and 0x105F0000 (eSE) [I]. PERIC1 I2C/SPI, other PERIC2, CMGP and 0x10680000 lack gates.
2. **The sensors are not behind a "CHUB"** [V]. The vendor DT puts them behind a Broadcom BCM4773 on SPI (`ssp,BCM4773`,
   VDT:20883), which also carries GPS power (`ssp-gps-pwr-en = gpp12-1`). No `chub`/`nanohub`/`contexthub` node.

## Matrix

| Function | Chip | Bus / address / GPIO (VDT line) | Vendor driver (F/) | Mainline / out-of-tree driver | Our state | Class | Next step |
|---|---|---|---|---|---|---|---|
| Boot, UFS | Exynos UFS | SoC | `drivers/scsi/ufs` [A path] | mainline | working [N] | - | none |
| USB 2.0 host/gadget | DWC3 + PHY | DTS:547-565 | `drivers/usb/dwc3` | mainline | working [N] | - | none |
| USB 3.x SuperSpeed | combo PHY | - | `drivers/phy` [A] | not for 2100 [I] (artifact 03: USB 2.0 only) | missing [I] | B | confirm speed with `lsusb -t` |
| USB-C / PD 9 V / CC | MAX77705 | hsi2c_2 0x66, irq gpa1-6 (VDT:18962) | `drivers/usb/typec` [A path] | T/ `max77705_typec` (not mainline) | working [N] | - | optional auto-PD from omnipha S10 |
| Charger 5/9 V | MAX77705 | 0x69 (DTS:479) | `drivers/battery/charger/max77705_charger` | `max77705_charger.c` | working [N] | - | omnipha S10 `65c7db5cb`, `861096d2a` (artifact 57 4a) |
| Fuel gauge | MAX77705 | 0x36 (DTS:488) | `drivers/battery/fuelgauge` | `max17042_battery.c` | working [N] | - | none |
| 25 W direct charge (PPS) | NXP PCA9468 | hsi2c_2 0x57 (VDT:18984) | `drivers/battery/charger/pca9468_charger`, `sec-direct-charger` (VDT:7208) | no mainline; **Google's Pixel/gs driver** (`bms/pca9468_charger.c`, [gs-6.12 tree](https://github.com/0xnullsect0r/android_kernel_google_gs-6.12_google-modules)) | missing | B (high risk) | port the gs101 driver + PPS requests in typec; read-only probe first |
| Wireless charging | `idt,mfc-charger`; driver handles **IDT P9320 or Samsung LSI S2MIW04** by chip ID ([mfc_charger.h](https://github.com/FlopKernel-Series/flop_exynos2100_kernel/blob/dc17ad08a8/drivers/battery/wireless/mfc_charger.h)); which one is fitted is unknown | hsi2c_3 0x3b, en gpb5-1, int gpa3-1 (VDT:19023) | `drivers/battery/wireless/mfc_charger.c` | none; downstream `idtp9415.c` (Xiaomi) is a different IDT part, reference only | not tried; a pad may charge with chip defaults [A] | B (high risk) | lay on a pad, watch `power_supply`, read chip ID only |
| Reverse wireless (PowerShare) | same IC, TX mode (`CONFIG_WIRELESS_TX_MODE`) | same | same | none | missing | B (after RX) | after RX driver |
| PMICs | S2MPS23 (0x1f, ACPM), S2MPS24 (0x2f, ACPM), S2DOS05 (hsi2c_1 0x60) | VDT:29478, 29808, 18873 | `drivers/mfd`, `drivers/regulator` | S2DOS05 mainline; S2MPS via T/ ACPM drivers | working [N] | - | add rails only as needed, constraints from VDT |
| Power key, volume keys | S2MPS23, gpio-keys | gpa0-4, gpa0-3 (DTS:54-73) | gpio-keys | mainline | enabled; omnipha reports power OK, volume unmeasured [N] | - | ticket A3 |
| Flip/book cover detect | two hall switches (`hall_ic`) | cover gpa3-6, certify gpa0-2, both active low (VDT:7301) | `drivers/input/misc/hall` | `gpio-keys` | not in DTS | **A** | ticket A1 |
| RTC | S2MPS23 | ACPM | `drivers/rtc` [A path] | T/ `rtc-s2mps23-acpm` | enabled; works on omnipha [N] | - | ticket A3; alarm wake is in `fix/suspend-148` |
| Watchdog | SoC | - | - | mainline | working [N] | - | none |
| CPU idle, cpufreq, thermal | ACPM, TMU | artifact 63 | `drivers/thermal/samsung` | partly T/ | working [N]; cpufreq is built `=m` [V cfg] | - | ticket A3: confirm module loaded and cooling devices bound |
| Board thermistors (AP, Wi-Fi, LTE, NR, flash; mmW disabled) | NTCs (`samsung,sec-thermistor`) | ADC channels (VDT:6909-6974); ADC provider not traced | `SEC_PM_THERMISTOR` [path not checked] | `ntc_thermistor` + an IIO ADC; `EXYNOS_ADC` off | missing | B | trace the `io-channels` provider |
| Memory clock (MIF) | ACPM DVFS | artifact 62 | devfreq [A path] | none upstream | experimental module [N] | B | settle, make default |
| Phone panel | S6E3HAD, DSC | DECON0/DSIM0 (VDT:483) | `drivers/video/fbdev/exynos/panel/s6e3had` | none | simpledrm (DSI-1) + backlight [N] | C | real KMS: artifact 52 slices |
| 120 Hz, vblank, DPMS, AOD, HBM, mAFPC | same | same + `samsung,panel-mafpc` | same + `dpu30` | none | missing | C (with panel KMS; AOD/HBM after) | - |
| DisplayPort video | SoC DP + MAX77705 alt mode | `displayport@10AB0000` | `dpu30/displayport_drv.c` | none (our `p3s_dp*`) | working with vblank [N] | - | fold into one KMS (artifact 52) |
| DisplayPort audio | DP SST + `samsung,dp-dma` fed by **PL330 pdma0 0x1a510000** (the vendor `dp_dma` node's `dmas` points at it) [V] | - | `sound/soc/samsung/dp_dma.c` | PL330 mainline (`=y` in merged6, no DT node); DP-DMA glue none | missing | B (PL330 reachability and clocks unproven) | add pdma0 node, `dmatest`, then ASoC card + DP SDP config. ABOX probably not needed [I] |
| GPU GLES | Mali-G78 MP14 | SoC | `drivers/gpu/arm` [A path] | Panfrost + patches | working, 130 MHz cap [N] | - | - |
| GPU full clock | same | OPPs 82.9-130 MHz; `vdd_g3d` is a **fixed** regulator (DTS:111) | ACPM DVFS | - | capped | B (voltage hazard) | find who sets G3D voltage before adding any OPP |
| GPU Vulkan | same | - | - | panvk has no v9/G78 (artifact 03) | missing | C | userspace (Mesa); wait for upstream |
| Video codec | MFC (2 cores) | `samsung,exynos-mfc` | `drivers/media/platform/exynos/mfc` | `s5p-mfc` has no 2100 compatible | missing; `MEDIA_SUPPORT` off | C | read MFC version register, compare with `s5p-mfc` variants |
| JPEG, scaler, G2D, NPU/DSP | SoC blocks | VDT | `drivers/media/platform/exynos/{smfc,scaler}` | none for 2100 | missing | C (low priority) | leave |
| Wi-Fi | BCM4389 | PCIe0 | bcmdhd | brcmfmac + patches | working [N] | - | - |
| Bluetooth | BCM4389C1 | UART serial_1, BT_EN gpm8-0, wake gpp14-0, hostwake gpa2-3 | `samsung,bcm43xx` | `hci_bcm` mainline | hci0 never listed [N] (artifact 64) | **A** (diagnosis; may become B) | ticket A2 |
| Loudspeaker + earpiece amps | **two** CS35L41 | hsi2c_19 0x40 (bottom, reset gpb1-0), 0x41 (receiver, reset gpb1-3) (VDT:19704, 19659) | `sound/soc/codecs/cs35l41` [A path] | `cs35l41` mainline | probe only; DT says `cs35l40`, vendor says `cs35l41`; `sound` node disabled (DTS:801-815) | C (needs ABOX) | ABOX first |
| Audio DSP and card | ABOX (Calliope), `samsung,unbound-prince` | UAIF, VDT:5736 | `sound/soc/samsung/abox` | only clocks in mainline; t2s `abox2100`, pulpoff `exynos990-abox.c` | missing | **C** | settle omnipha's "DSP clock path blocked in bootloader firmware" against t2s: boot Calliope, read its state, nothing else |
| Microphones | 3 digital mics, MICBIAS1-3 = `micbias_1p8_pmic` (LDO30, 1.8 V) | ABOX DMIC (VDT:5736 routing) | ABOX | - | missing | C (with ABOX) | - |
| USB audio | external | USB | - | `SND_USB_AUDIO=y` | kernel ready [V cfg]; userspace artifact 55 | - | use it meanwhile |
| Haptics | Cirrus CS40L25A, linear motor | hsi2c_0 0x40, irq gpm18-0, reset gpg0-0 (VDT:18826) | `drivers/vibrator/cs40l2x` | mainline only `cs40l50`; **Google's cs40l2x** ([google_amplifiers `cs40l25/`](https://github.com/freak07/google_amplifiers), Pixel 4 `drivers/misc/cs40l2x.c`) | missing | B | add `hsi2c_0`, port cs40l2x, load vendor `.wmfw` |
| Touchscreen | S6SY792 (`slsi,slsi_ts`) | hsi2c_8 0x48, irq gpa1-0 (VDT:19248) | `drivers/input/sec_input/slsi` | `s6sy761.c` + omnipha changes | working [N] | - | - |
| S Pen digitizer | Wacom W9020 (ic_type 0x233c) | hsi2c_9 (0x105E0000) 0x56, irq gpa2-4, fwe gpm25-0, AVDD `wacom_avdd` = LDO20 **3.3 V** (VDT:19302, 29861) | `drivers/input/sec_input/wacom` | `wacom_w9000.c` (Samsung-tablet Wacom: w9002, w9007a) is close; `wacom_i2c.c` generic. Neither lists w9020; search found no w9020 port | not in DTS; drivers off | B | add `hsi2c_9`, LDO20, try the w9007a report format with a new compatible |
| S Pen BLE (air actions) | pen over Bluetooth | - | userspace | - | missing | - (needs BT) | later |
| Ambient light (rear) | ams TSL2510 | hsi2c_6 0x29, int gpa2-7 (VDT:19142) | `drivers/optics/tsl2510.c` | `iio/light/tsl2510.c` | enabled (DTS:516), works on omnipha [N] | - | ticket A3 |
| SAR / grip | Semtech SX9360 | hsi2c_13 (0x11EB0000) 0x28, irq gpa3-0 (VDT:19503) | `drivers/sensors/sx9360.c` | `iio/proximity/sx9360.c` mainline | no bus node, `SX9360` off, PERIC2 USI13 gate missing [I from address] | B | add clock gate and node; mainly useful with the modem |
| Accelerometer, gyro, magnetometer, barometer, proximity, under-display light | sensors behind BCM4773; **part numbers are reported by the hub firmware, not in the DT; not identified** | spi_7 (0x11EC0000), int gpa4-0, batch gpa0-5, req/resp/host GPIOs (VDT:20883) | `drivers/sensorhub/brcm` (SSP + BBD) | none mainline; omnipha S10+ BCM4775x SSP-to-IIO bridge | missing | **C** | SPI2 clock + controller, power the hub, read its chip ID with the S10+ bridge; needs vendor `lhd` and patch blob (artifact 57) |
| GNSS | inside BCM4773 (silicon marking not verified) | same SPI, power gpp12-1 | BBD + Android `lhd`/`gpsd` | none (`GNSS` off) | missing | C (proprietary userspace daemon; could end as D) | after the hub transport |
| Modem (LTE/5G data) | Samsung Shannon S5123 | PCIe + shared memory, mailbox 0x15940000 (VDT:5114, 5167) | `drivers/soc/samsung/cpif` | none mainline; omnipha `feat/cp-ipc-252` | missing | **C** | omnipha `exynos-cpboot` (in main), CP boot only, radio read-only, EFS never written (artifact 57) |
| SMS | same | same | RIL | omnipha `p3s-modemd` | missing | C (after data) | - |
| Voice calls | modem + ABOX voice path + mics + earpiece | - | ABOX + RIL | none | missing | C (last) | - |
| Cameras: main | S5KHM3 (108 MP); a `hm1` module node is also declared. Lens-to-sensor mapping is [I] | `is_sensor_hm3/hm1` (VDT:3400, 4150) | `drivers/media/platform/exynos/camera` | no sensor driver, no CSIS/ISP | missing | C | camera slices below |
| Cameras: ultra-wide, two teles, front | IMX563; 2x S5K3J1; S5KGH1 (VDT:868-2681); roles [I] | same | same | none | missing | C | - |
| Camera OIS, actuators, EEPROMs | OIS MCU (VDT:837), AK737x VCMs (VDT:19221-20548), 5 EEPROMs | I2C/SPI | same | `ak7375.c` near ak737x [I] | missing | C | - |
| Laser autofocus | ST multizone ToF ("vl53l5") | spi_16 (0x10960000), int gpg2 (VDT:21116) | `drivers/sensors/vl53l5` | mainline only `vl53l0x`; ST's ULD user-level API for VL53L5CX exists on GitHub | missing | B (no SPI node, clock missing) | with camera or as a ToF IIO driver |
| Camera power | S2MPB02 sub-PMIC (~19 rails) | hsi2c_38 0x59, **CMGP** (VDT:20177-20345) | `drivers/mfd/s2mpb02-core.c` | no mainline; search hits are Samsung downstream copies | missing | B (needs CMGP clocks; voltage hazard) | first camera slice |
| Flash / torch LED | S2MPB02 LED, gated by gpb5-3 (flash), gpg0-4 (torch) | VDT:859 | `drivers/leds/leds-s2mpb02.c` | no mainline; same downstream copies | missing | B (after S2MPB02; LED current hazard) | - |
| NFC (+ card emulation) | `pn547` binding; config says SN100U | hsi2c_6 0x2b, irq gpa1-2, ven gpg0-1, firm gpp13-1, clk-req gpa4-1, PVDD LDO26 (VDT:19125) | `drivers/nfc/pn547.c` | `nxp-nci` (`nxp,nxp-nci-i2c`) mainline | bus exists and enabled; `CONFIG_NFC` off | B (ref clock `oscclk_nfc` not provided by our tree [I]; SN100 on nxp-nci unproven) | first slice (DT+config only): enable nxp-nci, check NCI init |
| Secure element | NXP eSE (`p61`, spi_5 0x105F0000) and Samsung K250A (`sec_k250a`, hsi2c_31 0x23, LDO28) | VDT:20831, 20017 | `drivers/nfc/p61.c`; K250A path not checked | none | missing | **D** | none. `CONFIG_ESE_USE_TZ_API=y`; payment-class use needs vendor applets, keys and the TEEGRIS trusted OS |
| Fingerprint (ultrasonic, under display) | Qualcomm QBT2000 binding (omnipha calls it QBT2608) | wuhb gpa1-1, ipc gpa1-3, SPI gated (VDT:7192) | `drivers/fingerprint/qbt2000_common.c` | none mainline; t2s has an experimental port needing TEE (artifact 03) | missing | **D** | none. `FINGERPRINT_SECURE=y`, `CONFIG_TZDEV`: capture and matching run in a TEEGRIS trustlet (`tz_mode`, `qbt2000_send_tz_cmd`); no TEEGRIS client on mainline; secure-world ownership of the SPI is [I] |
| UWB | NXP SR100 | spi_10 (0x11f20000), irq gpa2-2, ce gpp13-2 (VDT:20976) | `drivers/uwb/sr100.c` | none | missing | **D** for use (kernel part B) | kernel appears to be an SPI transport with userspace firmware download [I]; ranging needs NXP's closed Android HAL and firmware |
| MST (magnetic payment) | **not present**: no `mst` node in VDT, no config symbol [V] | - | - | - | n/a | - | - |
| microSD, headphone jack, notification LED, IR | not on this model [A] (no nodes seen) | - | - | - | n/a | - | - |
| SIM / eSIM | on the modem | - | cpif | - | missing | - (with modem) | - |
| Suspend to RAM / s2idle | SoC + PMIC | - | `drivers/soc/samsung/cal-if` | partial: omnipha `fix/suspend-148` | missing | C | PMIC IRQ domain + RTC alarm wake (artifact 57) |

Vendor nodes with no user-visible function (`abc_hub`, `input_booster`, `sec_debug`, audio debug) are left out.

**Class counts (matrix rows):** A 2, B 15, C 17, D 3 (rows with `-` are done, absent or follow another row).

## Firmware blobs

Present in `firmware-stock/` [V by name]: `abox_tplg.bin`, `calliope_{sram,dram}{,_2}.bin`,
`cs35l40-{bot,rcv}-dsp1-spk-prot{,-calib}.{wmfw,bin}`, `cs40l25a*.{wmfw,bin}` (also `cs40l20.*`), BCM4389 `.hcd` patches.
Wi-Fi: artifacts 03 and 17 [N].

| Function | Blob | Source |
|---|---|---|
| S Pen | `w9020_p3_c0..c3.bin` (for updates) | `F/build/vboot/vendor/firmware` (branch floppy-main) [V] |
| Touch | `y792_p3.bin` (update only) | same [V] |
| Laser AF | `p3_vl53l5.bin`, `p3_00_generic_xtalk_shape.bin` | same [V] |
| Cameras | `setfile_{hm3,hm1,imx563,3j1_tele1,3j1_tele2,gh1}.bin`; ISP and OIS firmware (names not traced) | VDT; vendor partition |
| Sensor hub / GNSS | SSP/BBD patch blobs, `lhd` | stock vendor partition (artifact 57) |
| Modem | `radio` partition, NV from `cpefs`/EFS (read only) | phone |
| MFC | vendor MFC firmware (name not traced) | vendor partition |
| NFC / UWB | vendor `libsn100u_fw.so`, UWB firmware (artifact 03) | vendor partition |
| Wireless charger, PCA9468 | none required to run [A] | - |

## Dependencies

- **Calls** = modem (boot, IPC) + ABOX (voice path) + mics + earpiece amp. SMS and data need only the modem.
- **Speakers / mics** = ABOX DSP boot + its clock path + card. CS35L41 alone gives no sound.
- **DP audio** = PL330 pdma0 node + DP-DMA/ASoC glue + SDP setup in our DP module. Independent of ABOX [I].
- **Sensors and GNSS** = PERIC2 SPI clock + SPI controller + hub driver + patch blob + `lhd` userspace.
- **Camera** = CMGP clocks + S2MPB02 rails + power domains + sensor drivers + CSIS + ISP + actuators/OIS. Flash LED
  shares S2MPB02.
- **SAR, UWB, laser AF** = new PERIC clock gates (and an SPI controller for the last two).
- **S Pen / haptics / NFC** = independent of everything else.
- **Suspend** must be revisited after every new driver (modem and audio make it much harder).

## Hazards (put these into every ticket)

1. **Regulators.** A declared PMIC rail with no consumer and no `regulator-always-on`/`boot-on` may be switched off at
   late init; a wrong voltage can destroy a part. Copy `min/max-microvolt`, `boot-on`, `always-on`, `initial-mode`,
   `ramp-delay` from VDT exactly (never from Flop's DT, which is edited, artifact 59). Examples: `vdd_ldo2` 1.60-1.95 V
   always-on (VDT:29692), `wacom_avdd` 3.3 V boot-on (VDT:29861), `vdd_ldo26/27` 1.8 V, `micbias` 1.8 V. Our DTS
   declares `ldo26/27` without voltage constraints today.
2. **Clocks.** Enabling an I2C/SPI instance whose gate our clock driver lacks can hang boot (SError or bus stall) [I].
   Check the gate mapping against the vendor clock table, build new drivers `=m`, load by hand, watchdog on, keep the
   previous boot image.
3. **CS35L41 boost.** Our DT sets `boost-ind-nanohenry=1000`, `boost-cap-microfarad=15`; the vendor node shows
   `boost-peak-milliamp=4100` and no inductor/capacitor values. Their origin is unverified: check before any playback.
4. **Charging (PCA9468, wireless, TX mode), flash LED, haptics, GPU OPPs**: each can overheat or damage hardware. None is
   class A. Start read-only (ID registers), with limits below vendor values.
5. **Modem**: opens shared memory and powers a transmitter; never write EFS/`cpefs`.

## Roadmap

### A: ready to dispatch (one worker slice each)

**A1. Cover (flip/book) hall switch.** DT only. `CONFIG_KEYBOARD_GPIO=y` [V cfg]. `gpa3` is in `pinctrl_cmgpeint`, the
same controller as the volume keys (`T/.../exynos2100.dtsi:1208-1275`) [V].
In DTS, add to `&pinctrl_cmgpeint` (values from VDT: function 0xf, no pull, drive 0):

```dts
	hall_cover: hall-cover-pins {
		samsung,pins = "gpa3-6";
		samsung,pin-function = <0xf>;
		samsung,pin-pud = <0>;
		samsung,pin-drv = <0>;
	};
```

In the existing `gpio-keys` node add `&hall_cover` to `pinctrl-0` and:

```dts
		cover-switch {
			label = "Cover";
			gpios = <&gpa3 6 GPIO_ACTIVE_LOW>;
			linux,input-type = <EV_SW>;
			linux,code = <SW_MACHINE_COVER>;
			debounce-interval = <50>;
		};
```

(`SW_MACHINE_COVER`, not `SW_LID`, so logind does not try to suspend.) The certify switch (gpa0-2) is left out: it
detects Samsung covers. If `gpio-keys` fails to probe the volume keys die too, so keep the previous image at hand.
Check: `evtest` on the gpio-keys device; hold a magnet or a cover to the panel; `SW_MACHINE_COVER` toggles 0/1.

**A2. Bluetooth diagnosis and bring-up.** No DT change; node and `BT_HCIUART_BCM=y` exist [V].
Step 1, no rebuild: save the full unfiltered `dmesg`; put `brcm/BCM.samsung,p3s.hcd` (header-stripped, artifacts 17, 64)
into the rootfs; rebind the serdev device (artifact 64 step 9); `btmgmt info`.
Step 2 if still silent: build with `patches/bluetooth/0003-firmware-builtin.config` (firmware stays private, untested).
Step 3 by first error line: artifact 64 section 3 (`0001` at 115200, `0002` dynamic debug).
Check: `hci0` in `btmgmt info`, `bluetoothctl scan on` finds devices.

**A3 (verification, not a class A item).** Read-only on the phone, no build.
- `cat /sys/bus/iio/devices/*/name`; the illuminance channel changes under a lamp (TSL2510).
- `evtest`: power, volume up, volume down.
- `hwclock -r` against `date -u`; `/sys/class/rtc/rtc0/hctosys` = 1.
- `lsmod | grep cpufreq`, `ls /sys/devices/system/cpu/cpufreq/`, `cat /sys/class/thermal/cooling_device*/type`. If CPU
  cooling devices are missing, add the module to `/etc/modules-load.d/` (artifact 63).
- `tr ' ' '\n' </proc/cmdline` for the bootloader hardware revision: confirms overlay 7.

### B: small driver work, suggested order (value / risk)

1. **MAX77705 charger fixes** (omnipha S10 commits): low risk, pure port.
2. **Haptics**: `hsi2c_0` node (verify its gate), port Google's cs40l2x.
3. **S Pen**: `hsi2c_9` + LDO20 + driver variant.
4. **NFC**: config+DT on the existing bus first, then the clock.
5. **DP audio**: pdma0 node + `dmatest` first.
6. **Suspend prerequisites** (first slice of C "suspend"): RTC alarm and PMIC IRQ.
7. **Wireless charging RX**, then TX. 8. **PCA9468** from the gs101 driver. 9. **GPU clock/voltage**. 10. **MIF** on by
   default. 11. **Clock gates for PERIC1/PERIC2** (enables SAR, UWB, laser AF, sensor hub). 12. **SX9360**, thermistors,
   USB 3. Camera power and flash go with the camera work.

### C: first slice of each

| Item | First slice (stop after it) |
|---|---|
| Panel KMS (120 Hz, AOD) | artifact 52 slice order; keep simpledrm as fallback, module loaded by hand |
| ABOX audio | load Calliope, prove the DSP clock runs; answer the omnipha-vs-t2s conflict (artifact 50) |
| Modem | omnipha `exynos-cpboot`: CP reaches online state, no userspace daemon |
| Sensor hub | SPI2 clock + controller, read hub ID; inventory the blobs `lhd` needs |
| GNSS | after hub transport: does stock `lhd` run under Linux at all? |
| Camera | CMGP clocks + S2MPB02 rails (VDT constraints) + one sensor chip-ID read. Raw Bayer via CSIS next (m1dnight 990 series as reference); ISP is out of reach for now |
| MFC | read MFC version register, match against `s5p-mfc` |
| Suspend | RTC alarm wake + PMIC IRQ from `fix/suspend-148` |
| Vulkan | none; watch Mesa panvk |

### D: do not schedule

Fingerprint, secure element, UWB (use). Reasons in the matrix. D rests on the vendor interface and config read here, not
on an attempt.

## Gaps

- No phone check; every "working" is [N].
- Board revision of our unit unverified.
- Not identified: IMU, magnetometer, barometer, proximity, GNSS silicon, which wireless-charger IC, NFC die, motor.
- Gate mapping of `hsi2c_0/3/9/13/31` and SPI instances is [I].
- Out-of-tree hits were found by name, not read. t2s, m1dnight and pulpoff drivers were not re-reviewed.
- Vendor paths marked [A] were not listed. D arguments use config symbols and a grep of the vendor driver, not a full read.
