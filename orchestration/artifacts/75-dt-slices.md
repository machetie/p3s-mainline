# 75. DT slices: hall switch, NFC, S Pen

2026-12-23. Built on <build-host>, the phone was not touched, nothing was booted. No boot image made.

Labels: [V] verified (file, command or build), [I] inferred, [A] assumed.
`DTS` = `src/wt-dtslices/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts`. `VDT:L` = stock merged DT (artifact 65).
`F:` = FlopKernel `dc17ad08a8`. That our unit uses stock overlay rev 0x16..0x20 is [A].

## Deliverables

- Branch `dt-slices` (base 689dd2807), worktree `src/wt-dtslices`, also on <build-host> (`src/wt-dtslices`).
- `patches/hall/` (1), `patches/nfc/` (1), `patches/spen/` (2). `git am` of hall, nfc, spen in that order onto
  merged7 67b3aa22f succeeds, and each set also applies alone there with `git am -3` [V].
- `out/extmods-dtslices/`: `nfc.ko nci.ko nxp-nci.ko nxp-nci_i2c.ko wacom_w9000.ko`, `SHA256SUMS`. vermagic
  `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, same as `out/extmods-merged7m` [V]. MODVERSIONS is off, so
  vermagic alone does not prove ABI. The base `.config` comes from a tree with `ARM_EXYNOS2100_ACPM_MIF_DEVFREQ`
  (diffconfig shows it as a new `n` symbol here), so it is not an exact match for this base. Load only on a kernel built from this base or merged7 with the same config.
- No `drivers-oot/spen/`: the in-tree `wacom_w9000` needed only a variant.

Build (<build-host>): `M="make -C src/wt-dtslices O=$HOME/s21Ultra/build/dtslices ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-"`
`$M W=1 exynos/exynos2100-p3s.dtb exynos/exynos2100-p3s-hs.dtb`, then `$M -j16 Image modules`.
Config = `build/v103-merged7m-hs/.config` + `p3s_nfc.config` + `p3s_spen.config`, `INITRAMFS_SOURCE=""` (the file is not
in a fresh build dir). Both DTBs build; the W=1 warnings are the same 4 lines as at 689dd2807 [V]. `dt_binding_check`
was not run. checkpatch: missing Signed-off-by and the Co-Authored-By form on each commit, undocumented-compatible
warning fixed by the yaml hunk, MAINTAINERS notes for the new config fragments.

## 1. Hall switch

Evidence [V]: VDT:7301-7319 `hall_ic`, `hall` = gpa3-6 active low; VDT:8801-8806 pin function 0xf, pud 0, drv 0.
Change: DTS:78 `cover-switch`, DTS:428 pinctrl. No `wakeup-source`.

**Code is `SW_MACHINE_COVER`, not `SW_LID` as the task said.** The matrix (artifact 65, A1) says
`SW_MACHINE_COVER` explicitly, because logind suspends on `SW_LID`. To change it, replace the one token in DTS.

At boot: `gpio-keys` (built in) claims gpa3-6 together with the volume keys.

Test:
1. `evtest` on the `gpio-keys` device: `SW_MACHINE_COVER` listed. Volume keys still work.
2. Magnet or flip cover over the screen: value 1; removed: 0. Which spot of the panel triggers is unknown.
3. Stop: volume keys gone or `gpio-keys` probe error: boot the previous image. Value stuck at 1 with nothing
   nearby: polarity is wrong, do not let userspace act on it.

## 2. NFC (first slice)

Evidence [V]: VDT:19125-19139 `pn547@2B` on hsi2c_6: irq gpa1-2, ven gpg0-1, firm gpp13-1, clk_req gpa4-1, all
active high, PVDD = LDO26. Pin states from VDT `nfc_en`, `nfc_firm`, `nfc_clk_req`. IRQ level-high: F:
`drivers/nfc/pn547.c:98` defines `FEATURE_NFC_IRQ_LVL_TRIGGER`. The `nfc_irq` pin state (input interrupt, pud 0)
has no stock counterpart [A]. Change: DTS:594 node, DTS:441 and 1066 pins,
`arch/arm64/configs/p3s_nfc.config` (4 x `=m`).

### Reference clock: not added. What is missing

- [V] `oscclk_nfc` is vendor clock 0x992 (VDT:19130) = `OSC_NFC` = `VCLK_CLKOUT1` (F:
  `drivers/clk/samsung/clk-exynos2100.c:1102`).
- [V] CLKOUT1 is PMU `0x15860000 + 0xA0C`: mux bits [13:8] = 0 (TCXO), bit 0 = 1 disables (F:
  `drivers/soc/samsung/cal-if/exynos2100/clkout_exynos2100.c:10-19`, `cal-if/ra.c:628`).
- [V] Stock's only `clk_prepare_enable` (whole file grepped) is pn547.c:247, in the clk_req IRQ handler, which is requested only
  with `pn547,clk_req_wake` or `pn547,irq_all_trigger`. VDT has neither. So [I] the driver never enables it on this
  phone, and either boot firmware leaves CLKOUT1 on, the pad function 2 on gpa4-1 gates it in hardware, or the chip
  has another clock source.
- Missing in our tree: a provider for CLKOUT1. `drivers/clk/samsung/clk-exynos-clkout.c` handles one output at
  0xA00 (line 25), has no exynos2100 match, and the PMU node is not bound by `exynos-pmu` (exynos-pmu.c:481).
  Also a consumer: `nxp-nci` takes no clock.

### At boot

Node is `okay`. Nothing binds unless the modules are installed: they are only in `out/extmods-dtslices/`, and
`p3s_nfc.config` is not in the defconfig. **If the .ko files go into `/lib/modules` with depmod, udev autoloads
`nxp_nci_i2c`** (it has OF and I2C aliases) [V alias]. If you merge the fragment into the image, blacklist the module
or set the node `disabled`. With no module loaded the pin states are not
applied (default pinctrl is set when a driver binds), so the pins stay as the boot firmware left them.

### Test

1. `cat /sys/kernel/debug/regulator/regulator_summary | grep ldo26`: enabled (needs the light sensor bound; `nxp-nci`
   cannot claim it). If off: stop.
2. Read only: `devmem 0x15860a0c` (needs devmem [A]). Record it. Bit 0 = 0 and bits [13:8] = 0 means the clock runs.
   Do not write it in this test.
3. `insmod nfc.ko; insmod nci.ko; insmod nxp-nci.ko; insmod nxp-nci_i2c.ko; dmesg`. Expected: no error, device under
   `/sys/class/nfc/nfc0`. Probe alone does not talk to the chip [I].
4. `nfctool -d nfc0 -1` (neard) powers it up and runs NCI CORE_RESET/INIT. Expected: success, `Powered: Yes`.
   SN100 behind `nxp-nci` is unproven. A tag poll will probably fail without the clock.
5. Stop: I2C timeouts or errors, `irq .. nobody cared`, a climbing IRQ count in `/proc/interrupts`, or light sensor
   reads on the same bus failing: `rmmod nxp_nci_i2c`. Never write `/sys/class/nfc/*` firmware download.

## 3. S Pen digitizer

Chip and protocol [V]: W9020 (`ic_type 0x233c`, VDT:19302-19325), 0x56 on hsi2c_9, irq gpa2-4 level low
(F: `wacom_i2c.c:3056`), fwe gpm25-0, AVDD LDO20. Raw I2C, not HID: mainline `wacom_i2c.c` cannot drive it (it
issues HID get-report). F: query = plain 32-byte read, record at offset 16 (`wacom_i2c.c:344`); coordinates = 16
bytes in the `wacom_w9000` layout (status, x, y, pressure, height). Stock reads 17 bytes and dispatches on
`status & 0x0F` (`wacom_i2c.c:1452`: 1 coordinates, 3 AOP, 13 notification, 14 reply); the variant drops all but 1.
Stock does not send `COM_SAMPLERATE_START` at probe (it assumes sampling, `wacom_i2c.c:2995`). Change: variant `wacom,w9020`
(`wacom_w9000.c:428`), DTS:629-650, `usi_9`/`hsi2c_9` in the dtsi (SPI 523, sysreg 0x28, USI04_I2C gates).
Orientation from `wacom,invert = <1 0 1>`: inverted-x + swapped-x-y. No firmware update code; fwe held low. The `epen_fwe` pin state has no stock counterpart [A]. Tilt
(bytes 8, 9) is not reported.

Gate: vendor clock 0x6e4 = `GATE_PERIC0_TOP0_QCH_USI04_I2C` [V] (`vclk.h`, base 1750 + 14); our driver defines
USI04_I2C the same way as USI00_I2C, which `hsi2c_1` already uses [V]. Never exercised on hardware.

**LDO20 voltage is not set.** Stock: 3.3 V, boot-on (VDT:29861, in the S2MPS24 sub-PMIC). Our driver exposes
S2MPS24 LDOs as switch-only (`s2mps2x-acpm-regulator.c:529`, voltage groups unmapped), so min/max cannot be given.
The rail keeps the bootloader/OTP value, which is unverified [A]. If it is below 3.3 V the chip may stay silent.

At boot: **a new I2C controller probes (built in)**, so a wrong gate could hang boot (hazard 2). `wacom_avdd` is
enabled at registration (boot-on) and is expected to be switched off at late init while no driver holds it. The
digitizer itself binds to nothing unless `wacom_w9000` is loaded; as with NFC, do not install it in `/lib/modules`.

Test (previous boot image at hand, watchdog on):
1. Boot reaches userspace. If it hangs or resets: roll back; the gate or bus is the suspect.
2. `dmesg | grep -i -E '105e0000|ldo20|wacom_avdd'`: no errors; `i2cdetect -l` shows the new adapter.
3. `insmod wacom_w9000.ko`. Expected: `Wacom W9020 Digitizer size X..Y..`, non-zero sizes; `evtest` lists
   ABS_X/Y, ABS_PRESSURE (max 4095 expected from VDT `max_pressure 0xfff`), ABS_DISTANCE.
4. If the query works but there are no events: first suspect is that sampling needs `COM_SAMPLERATE_START` (0x31).
   Pen out: hover gives BTN_TOOL_PEN; touch gives BTN_TOUCH and pressure; side button BTN_STYLUS; the four corners
   match the screen (libinput calibration or the DT flags if mirrored).
5. Stop: `Failed to query` (check rail enabled and voltage before anything else; do not scan or write the boot
   address 0x09), repeated `i2c receive failed` or a rising IRQ count: `rmmod wacom_w9000`.

## Open

- CLKOUT1 state on the running phone, then a provider if it is off.
- S2MPS24 LDO voltage table, so `wacom_avdd` can be constrained to 3.3 V.
- merged7 now has PDMA0 (67b3aa22f) on top of this base; the series applies there, DTBs were not rebuilt there.
