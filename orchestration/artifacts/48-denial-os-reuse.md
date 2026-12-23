# 48. What the Denial phone stack offers p3s

Read-only. Nothing built, run or flashed; no phone contact. Builds on artifacts 19 (the Denial org) and 21 (gs101 DECON vs
Exynos 2100), which are not repeated here.

Sources: `P` = https://github.com/denialwm/linux-perpetua/blob/6aadb3824a35/ (head of `perpetua/v7.3`; artifacts 19 and 21
read `40fbc179`). Commits: `https://github.com/denialwm/linux-perpetua/commit/<sha>`. `PW` =
https://github.com/denialwm/phonewave/blob/76b016ab31e5/ . "Not in our upstream" means the path is absent from
`src/mainline-v7.3`. GitHub code and commit search returned nothing for this fork, even for files that exist, so every
"absent" below rests on directory listings of the relevant folders, not on a full-tree search.

Labels: **V** verified (read in source), **I** inferred, **A** assumed.

## Short answer

One large item (a takeover KMS driver for the phone panel), a few small drivers, and some ideas. No DisplayPort driver,
nothing for MAX77705 charging or USB-C, nothing for Samsung audio. No Exynos 2100 support at all. (V, listings)

## 1. What Perpetua adds for oriole (gs101)

| Area | What is there | Shared with Exynos 2100? | Use to us |
|---|---|---|---|
| DECON, DPP | `P drivers/gpu/drm/exynos/gs101_drm_{decon,dpp}.c`, not in our upstream. Takes over the bootloader's state, frame-done vblank. `d9fe35c01ca1`, `265b445f1f06` (V) | Yes, with changes (artifact 21) | Panel KMS; vblank code for DP too (item 1) |
| DSIM | `gs101_drm_dsi.c` (V) | Registers largely match; do not use as is (artifact 21) | Read only |
| Panel | `panel-samsung-s6e3fc3.c`, `-s6e3hc4.c` (brightness through the DRM panel, 60/120 Hz), not in our upstream (V). No s6e3had in the panel folder (V) | Different panel | Pattern for a later s6e3had `drm_panel` driver (I) |
| DisplayPort | No gs101 or Exynos 2100 DP driver seen; the only DP file in `drm/exynos` is the old `exynos_dp.c`. The DECON driver is DSI (LCD) only (V) | - | No link or PHY code |
| DECON bandwidth | Minimum MIF 1352 MHz and DISP 310 MHz above 60 Hz, **set only in the gs201 match data**, not gs101 (`gs101_drm_decon.c`, `gs201_decon_soc`) (V) | Idea only | See item 2 |
| GPU | gs101 GPU node with ACPM clocks and OPPs (`P arch/arm64/boot/dts/exynos/google/gs101.dtsi`). Generic panfrost changes: raise the clock for late fences `38dc59989016`, `03e189ba5438` (V, titles only) | Mali-G78 both | Optional, performance; more power (I) |
| cpuidle / PMU | gs101 uses `c2`, `psci-suspend-param 0x10000`, plus upstream `drivers/soc/samsung/gs101-pmu.c` (V) | Same scheme (artifacts 31, 42) | Nothing new; we already ported the handshake |
| cpufreq | ACPM clock provider (`drivers/clk/samsung/clk-acpm.c`, upstream) with OPP tables in `gs101.dtsi` (V). That clock table is gs101-only in our tree (V) | ACPM yes | We have our own `exynos2100-acpm-cpufreq`; no gain now |
| devfreq | `drivers/devfreq/gs101-mif-devfreq.c` (`2a9b8e1865b8`), not in our upstream. Memory clock follows CPU clock; the commit reports memcpy 2 -> 12 GB/s (their number) | ACPM yes | Item 2 |
| Thermal | `drivers/thermal/samsung/acpm-tmu.c`, not in our upstream (we have `exynos_acpm_tmu.c`): Tudor Ambarus's `7cf93445f25b` with Noswad's changes on top, including a hard frequency cap on trip interrupt `f4b1ef9a5488` and a second TMU `f429e3aa62f6` (V) | ACPM yes | Item 4 |
| Charging | MAX77759 charger, MAX17042 gauge, TCPM/`tcpci_maxim` (upstream, plus small Perpetua changes `7043e4252f54`, `f8bb959a2c34`). No PCA9468 in `drivers/power/supply` (V). `max77705_charger.c` is upstream (V) | No: different chips | Nothing |
| USB-C controller | TCPCI (V). MAX77705 is a mailbox-firmware controller, so its contaminant and role code does not carry over (I) | No | Nothing for the moisture latch |
| USB PHY | `phy-exynos5-usbdrd.c`: `d48dfa91ec87` (mux SS lanes again on orientation change), `ec255f09281e` (log PIPE3 lock timeouts), both gs101 (titles only) | Same Samsung-LSI block family | Read `d48dfa91ec87` if SuperSpeed fails after a plug flip (I) |
| Haptics | `drivers/input/misc/cs40l25.c` (`388718817d8c`), I2C, not in our upstream (V) | Same chip as p3s | Item 3 |
| Audio | Google AoC (`sound/soc/google/gs101*.c`, `gs101_aoc_rproc.c`) plus upstream CS35L41 (V) | No: p3s uses Samsung ABOX | Only the speaker protection setup, later (PW `devices/oriole/README.md`, "Audio") |
| Modem | `drivers/net/wwan/shannon/` (`cd790afad836`..`64901753bf6a`: `shannon_pci.c`, `_ctrl`, `_ipc`, `_net`) with PW `dmail` and `rfsd` (V) | Modem family yes, link no | See below |
| Wi-Fi / BT | brcmfmac SAE/msgbuf fixes (`8368b12364a3`, `dd6893a4fd33`, `69d9f262fdaa`), BT `343c480883c5` and `5ddc7c1f6202` for BCM4389 (titles only) | Same BCM4389 (artifact 03) | Small extra |
| GNSS | `drivers/gnss/bcm47765.c` (V); stock p3s DT says `ssp,BCM4773` on SPI (V) | Different or unclear part | Not now |
| Suspend | Not working on oriole (PW `devices/oriole/README.md`) (V); images keep sleep off (PW `image/README.md`) | - | Nothing |

**Modem.** The stock p3s DT (decompiled r22, session scratch copy, lines 3343-3364) has `samsung,exynos-cp` for `s5123ap`
with `mif,link_name = "shmem"`: shared memory, not a PCIe data link. (V) So `shannon_pci.c` does not apply. The upper IPC
layer, `dmail` and `rfsd` are candidates only if their protocol matches; a shared-memory transport would still have to be
written. (I)

## 2. Exynos work beyond upstream

- **Exynos 2100: none.** No 2100 DTS in `arch/arm64/boot/dts/exynos`, no `clk-exynos2100.c` in `drivers/clk/samsung`. (V)
- **Exynos 990:** `exynos990.dtsi`, boards c1s/r8s/x1s/x1slte and `clk-exynos990.c` are in upstream. No
  `devices/<codename>` for any of them. (V) The dtsi history shows upstream authors only, so nothing seems added. (I)
- The Exynos-side additions I found are all Google Tensor gs101/gs201. (V for listed folders)
- The gs201/cheetah series (`84b76550779e` through `15f01cf480da`) is a worked example of adding a sibling Samsung-LSI
  SoC: chip ID, pinctrl, ACPM, clocks, PHYs, IOMMU, thermal, display, DTS, device. `37358a1d77d1` shows per-SoC match data
  in the DECON driver, the pattern for an `exynos2100-decon` compatible. (V)

## 3. Adding p3s to Perpetua and Phonewave

Perpetua (`P devices/README`, `P .claude/skills/add-device/SKILL.md`, the porting guide; the manual pages I saw have none):

- `devices/p3s/device` (`name`, `vendor=exynos`, `soc=exynos2100`, `boot=`) and `kernel.config` with
  `CONFIG_BUILTIN_DTB_NAME`; a new `arch/arm64/configs/exynos2100.config`; DTS with `/chosen/fdt-handoff`
  (`P Documentation/devicetree/bindings/arm/fdt-handoff.yaml`). (V)
- Three steps with gates: import only what is missing, boot as is, fix only what is proven broken. (V)
- For p3s this is a **new SoC** import (dtsi, clocks, pinctrl, ACPM, PMU), not only a new device. (V)
- `devices/check` and the rules forbid out-of-tree modules and module parameters that enable hardware. Our
  `p3s_dp`/`p3s_dpkms`, `exynos2100_c2` and `max77705_typec.dp_altmode=2` would not pass as they are. (V rule; I mapping)
- Vendor stacks are never imported; vendor code is a reference only. (V)

Boot chain:

- Stock p3s is boot header v3 with vendor_boot v3 (artifact 05). `android-gki` accepts header 3 or 4, and both its header
  comment and `devices/README` describe a v3 image with ramdisks in vendor_boot, where boot takes only the kernel. (V)
  Open: how Phonewave's early userspace would load on p3s. Our embedded initramfs sidesteps that for bring-up. (I)
- Samsung precedent: `gts7xllite` (Galaxy Tab S7 FE, Qualcomm) uses `boot=android-v2` (V). No Exynos precedent.
- Phonewave's install assumes bootloader `fastboot` (manual, "Install on a phone",
  https://github.com/denialwm/website/blob/main/manual/content/docs/install-on-a-phone.md). p3s is flashed through
  download mode, so that step needs our own method; their install screen has its own fastboot once running. (V manual;
  I for p3s)

Phonewave: `devices/p3s/device.toml` (hardware facts), `boot/build-boot.sh`, `boot/tail/` (`phone.conf`, stock firmware
list), private vault with the stock boot image as template (PW `devices/README.md`). (V)

## 4. What Denial and Phonewave expect at runtime

`PW devices/oriole/device.toml` records: codename, model, chassis, soc, dtb, display (panel, resolution, refresh), touch,
GPU, haptics input name, and `[boot]` (partitions, running, bootloader). (V)

Manual: https://github.com/denialwm/website/tree/main/manual/content/docs (`system-services.md`, `mobile-and-tablets.md`).

| Expectation | Required? | p3s today |
|---|---|---|
| Atomic KMS, GBM/EGL, GLES 3 on **one** KMS card; internal panel is `DSI-`/`eDP-`/`LVDS-` (artifact 19) | Yes | Panel on simpledrm: no vblank; its connector name was not checked on the phone and is probably not `DSI-` (A). `p3s_dpkms` creates a second KMS card with a DisplayPort connector (`dp/p3s_dpkms/drv.c`) (V), which Denial would not drive (artifact 19) |
| Kernel backlight associated with the panel | For brightness | We have a backlight driver; its association with the output is untested |
| logind suspend modes | Optional | Unsafe; Phonewave keeps sleep off anyway |
| UPower battery data; charge threshold | Optional | Not checked |
| PulseAudio protocol (`pipewire-pulse`) | Optional | No sound card |
| ModemManager or `dmail` | Optional; UI hides it | None |
| `hapticd` with an input force-feedback device | Optional | None (item 3 would give it) |
| `steinerd` sensors, fprintd | Optional | None |

## 5. Ranked: what to take

| # | Item | Problem | Effort | Risk | Label |
|---|---|---|---|---|---|
| 1 | gs101 DECON+DPP takeover driver, ported per artifact 21 (not its DSI host); reuse its vblank IRQ code in `p3s_dpkms` | (1) panel KMS and vblank; DP vblank | medium (DP vblank alone: small) | medium: S2MPU for buffers outside the splash, trigger ownership, clock handover | V registers (panel side); untested on p3s; DP reuse I |
| 2 | Memory-clock devfreq after `gs101-mif-devfreq.c` (104 lines) | (2) performance; maybe (1) DP underflow | small-medium, including a probe | medium: wrong ACPM domain may hang | I / A |
| 3 | `cs40l25.c` haptics | none of the five; cheap missing feature | small | low-medium: needs DT node (stock: I2C, 0x40) and stock `cs40l25a.wmfw`, `cs40l20.bin` | V chip match; I that it works |
| 4 | Hard frequency cap on a thermal trip: patch `exynos_acpm_tmu.c` with the idea of `f4b1ef9a5488`, or move to their `acpm-tmu.c` | (2) load bursts, not idle heat | small-medium (patch) / medium (move) | low-medium | V theirs; I need on p3s |
| 5 | `fdt-handoff` (`P arch/arm64/kernel/fdt-handoff.c`, from `71abf82400a9`) | bring-up robustness, not one of the five | small-medium | high if wrong: no boot; keep a rollback image | V code exists; A with S-Boot |

**Item 1, DP vblank.** `gs101_drm_decon.c` enables `DECON_INT_EN` (master, frame-done), clears `INT_PEND` by writing 1,
and calls `drm_crtc_handle_vblank()`. Artifact 21 rows 11-15 mark those registers the same on 2100. `p3s_dpkms` calls no
`drm_vblank_init()` today and fakes flip events (`drv.c:8-10`). The same handling should work on DECON2, using DECON2's
own interrupt line; DP runs in video mode, so frame-start may be the better event. (I) It does not fix the underflow.

**Item 2, first step.** Upstream's gs101 ACPM clock table orders `mif`=0, `int`=1, `cpucl0..2`=2..4
(`src/wt-water/drivers/clk/samsung/clk-acpm.c`). Our cpufreq driver uses ids 2, 3, 4 for the three clusters, which
matches, so MIF is **probably** id 0 on Exynos 2100. Not verified. The first step is to read the rate of domain 0 at
idle, under CPU load and during a DP scanout, and compare with the vendor's MIF table. Nothing I looked at exposes ACPM
`get_rate` to userspace, so this needs a small kernel or debugfs addition. Whether MIF sits at its floor on p3s is
unmeasured, and any link to the DP FIFO underflow is a hypothesis (artifact 40 suspects start order). Set no rates before
the reads make sense.

**Item 5, what it gains.** Today S-Boot still processes the stock vendor_boot/dtbo tree (artifact 05), our kernel uses
its own, and its memory map is written by hand (`exynos2100-p3s.dts`, artifact 21). fdt-handoff would take memory and
reservations from S-Boot's tree instead. It needs a stock-boot capture of that tree for the match description. (I)

Small extras: BCM4389 Bluetooth commits and the brcmfmac fixes (compare with omnipha's driver first).

## Not reusable

- DP link/PHY: nothing for Samsung DP or DECON2 setup. Their DP work is on Qualcomm and MediaTek (artifact 19).
- Charging and USB-C control: MAX77759/TCPCI code does not fit MAX77705; no PPS/charge pump.
- Audio: AoC is Google-only; nothing for ABOX. Fingerprint: Trusty-based, no use with p3s's Samsung TEE (I).
- GSA, Trusty, AoC drivers, gs101 pinctrl and clocks: Google-specific.
- `shannon_pci.c`: p3s links its modem over shared memory.
- Suspend: not solved there.
- Phonewave images and `flash.sh`: written for their listed phones; do not run them on p3s.

## Not checked

- Full Perpetua delta: the compare API failed here, and I did not walk the whole history.
- Panfrost, BT, brcmfmac and USB PHY commits were read by title only.
- ACPM domain ids, the DECON2 interrupt line, the gs201 MIF clock wiring, S-Boot's handling of the handed-over tree.
- Licences of individual new files (artifact 21 covers DECON/DPP/DSI: GPL-2.0-only).
