# 93. Idle power on p3s: first measurements (2026-12-23, kernel merged8a)

Measured on the phone with the battery gauge (`max170xx_battery/current_now`), 10 to 20 s averages, on battery, no USB
cable, one Wi-Fi SSH session open, Denial idle on the panel KMS driver (s7b). Raw logs on the phone in `/root/slice7/`
(`wifips.log`, `mifab.log`, `mifsoak.log`). Research on what the vendor kernel does: artifact 92.

## Numbers

| State | Current | Against the line above |
|---|---|---|
| Screen on (brightness 800 of 2047), Denial idle | 0.67 to 0.69 A | |
| Panel asleep, everything else the same | 0.48 to 0.50 A | display about 0.18 A |
| + Wi-Fi power save on | 0.45 A | about 0.04 A |
| + memory clock 2028 MHz (boot level is 3172 MHz) | 0.448 A | about 0.04 A |
| + memory clock 1716 MHz | 0.424 A | about 0.065 A below 3172 MHz |

The Wi-Fi and memory-clock rows were measured separately, each against its own baseline (0.477 to 0.498 A and
0.481 to 0.489 A); they were not combined in one run.

The idle floor with the panel asleep is about 1.8 W. That is the thing to fix: a phone should sit far below 0.1 A with
the screen off, even without suspend.

## Memory clock (MIF) details

- Module `exynos2100_acpm_mif` (in the module tree, not loaded at boot). `enable=1` then `target_khz`.
- 3172 -> 2028 -> 1716 MHz: each request answered and read back from the clock registers.
- **1352 MHz: the read-back decode returned 0 kHz**, so the module asked for 3172 MHz once and latched itself off
  (by design). The phone kept running. Whether the firmware really went to 1352 MHz with a clock setup the decode does
  not know, or refused, is open (artifact 92 question 1). The latch clears on module reload.
- The driver raised the level by itself while a big core was fast (`requesting 2288000` for one second during the
  1716 MHz run): the CPU floor works.
- **Switching soak:** 72 switches among 3172, 2028 and 1716 MHz, one every 2 s, while a one-thread memory checker
  wrote and hashed 340 x 256 MiB: 0 wrong read-backs, 0 bad blocks. Stopped by its own temperature guard after
  2.5 minutes (SoC 69 C; no fan was running), not after the planned 10. **Too short to make the lower clock a default.**

## Seen in a 10 s idle snapshot (screen on)

- Interrupts per second: timer 120, function-call IPIs 79, panel frame start 61, timer broadcast 56, IRQ work 25,
  the charger/gauge I2C bus 11.
- CPU sleep states: the deep state is used 60 to 98 % of the time depending on the core.
- The little cluster reads 1.9 to 2.2 GHz at idle under schedutil; the big and prime clusters 533 MHz.
- Runtime PM `active`, never suspended: UFS host (`rpm_lvl 3`, reading `auto_hibern8` fails, no clock gating), USB
  controller (`power/control = on`) and its PHY with no cable attached, the backlight device.
- PCIe: root port says "ASPM not supported"; ASPM and the L1 substates are disabled on the link to the Wi-Fi chip.
- Denial has `power/idleDpmsEnabled = false` in `/root/.config/denial/settings.json`: the screen never turns off by
  itself. The panel driver now supports screen off; turning this on is worth about 0.18 A whenever the phone is idle.

## Not measured

Any state with a USB cable or the monitor; charging; INT bus clock; UFS, PCIe or USB changes; the same numbers on the
old screen path (simpledrm) for comparison; anything under load.
