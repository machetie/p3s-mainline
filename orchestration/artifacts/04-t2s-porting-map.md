# t2s mainline port: porting map for p3s (SM-G998B)

Source: `jimmycarles9991-glitch/t2s-mainline-linux`, shallow clone at commit `46e6a906` (2026-12-18). Analysed 2026-12-22. Read-only; nothing from the repo was built or run.

Path notation. Repo-relative paths. Short names:
- **DTS** = `kernel/dts/exynos2100-t2s-firstlight-v113.dts`
- **0100** = `kernel/patches/0100-t2s-intree.patch` (line numbers are patch-file lines; target file named)
- **DPdrv** = `kernel/drivers/dp-out/t2s_dp_probe.c`
- **MUIC** = `kernel/drivers/max77705-muic/t2s_max77705_muic.c`
- **S21md** = `docs/S21_Exynos2100.md`

Evidence class: "repo says" means the author's claim in docs or comments; none of it was tested here.

## 0. Top findings for the port

1. **Do not flash the released `bootlinux.img` or any t2s build on p3s.** It is a repacked G996B stock boot image carrying the t2s DTB (`bootloader/pack.py:4`, build.sh pack step `tools/build.sh:511`, release v126).
2. The kernel's memory map and protected-region lists are an **8 GB t2s iomem snapshot** (DTS:213-250, DTS:2618 `t2s,g3d-regions`). G998B ships with more RAM (general knowledge, not from the repo), so these must be re-derived from the p3s before the first boot.
3. **Display is the hard part**: 1080x2400 is hard-coded in the stub, simplefb node, scanout driver, DSC PPS, DP glue and buffer-pool sizing. The scanout driver's boot-framebuffer mapping has a 16 MiB cap (0100:3697) that a 1440x3200x4 buffer (18.4 MB) exceeds.
4. **Buffer pool**: scanout buffers come from a fixed 96 MiB carveout that rounds allocations to powers of two (DTS:414-421). At 1440x3200 that is about 3 buffers of 32 MiB (my arithmetic), too few for one double/triple-buffered output, let alone two.
5. The only p3s code in the repo is `kernel/cpif-p3s/` (modem), and it is **not buildable as committed**: `.gitignore:23` (`modem*`) excluded its `modem_*` sources.

## (a) Build inputs that are not in the repo

| Input | Evidence | Where to get it |
|---|---|---|
| Stock boot image (`STOCK`, default `~/shtuff/s21-safe/boot-stock.img`) | `tools/build.sh:310,314`; `docs/build-and-flash.md:48-49` | Device or Samsung firmware AP tar. S21md section 14.3 (around line 2724) says the author's copy is the **Magisk-patched** image, not pristine. Must not already contain the stub (`tools/build.sh:315` area). For p3s: a G998B image for the exact installed build |
| Kernel base `e767a4ea70a3992c37ed604157d32f0dfbf9b1e3` | `README.md:112-113`; `docs/build-and-flash.md:32-35` | linux-stable or torvalds/linux. Verified on GitHub (torvalds/linux and gregkh/linux): 2026-10-03, "Merge tag 'probes-fixes-v7.3-rc5'", i.e. a 7.3-rc5 base. If `linux/` is missing, `tools/build.sh:366` clones current stable `--depth 1`, which may not match |
| `firmware/cs40l25a/*` (haptics) | `rootfs/initramfs.list:18-25`; `firmware/README.md` | Stock system/vendor `lib/firmware` of own device or firmware package. Required at build time (packed into initramfs) |
| `firmware/abox_tplg.bin`, `calliope_*.bin`, `rxse.bin`, `txse*.bin`, `AP_AUDIO_SLSI.bin` | `firmware/README.md` table | Same; installed to `/lib/firmware` on the running system |
| `bcmdhd_sta.bin_b1`, `bcmdhd_clm.blob`, `nvram.txt_*`, `bcm4375B1_semco_sem.hcd` | `firmware/README.md` table | Same; `/lib/firmware/brcm`. p3s needs whatever its own chip uses |
| `busybox` (arm64 static) | `tools/build.sh` inner script (apt-get `busybox-static:arm64`) | Debian, fetched by the script |
| `bootloader/stub.bin` | gitignored `*.bin`; `tools/build.sh:510` | Built by `bootloader/build.sh` with clang + ld.lld |
| Toolchain | `docs/build-and-flash.md:50-51` | Docker `debian:stable` (default) or host aarch64 gcc + dtc |
| Arch Linux ARM tarball | `tools/pushroot.sh:4` (default `/home/<user>/Downloads/ArchLinuxARM-aarch64-latest.tar.gz`, override `TAR=`); `docs/build-and-flash.md:78` | archlinuxarm.org (URL not given in the repo) |
| Mesa source 26.2.4 | `mesa/README.md` | Upstream Mesa; apply `mesa/patch_mesa_g78.py`. A prebuilt `mesa/mesa-g78.tgz` is committed and is what `tools/pushroot.sh` installs |
| `reference/` (stock Samsung kernel tree, stock DT dump `live.dts`, vendor zips) | `README.md:95`; `.gitignore`; `docs/DP_OUT.md:313-314` | Author-local only. For p3s: Samsung open-source release for G998B plus a live DT dump / DTB+DTBO from the device |
| Rootfs desktop (GNOME etc.) | `rootfs/rootfs.sh.in` installs no desktop | Installed by hand; not scripted |

Note: creating the persistent `rootfs.img` on userdata is **not scripted**. `rootfs/rootfs.sh.in:10-27` only mounts an existing `/android/linux/rootfs.img`; otherwise it extracts the tarball into a 3 GiB tmpfs (`:29`), which is lost on reboot.

### Build-integrity traps
- Docs say DTS v112 is compiled (`docs/build-and-flash.md:20`); the script compiles **v113** (`tools/build.sh:481`).
- `build.sh` writes `artifacts/boot-mainline121usb.img` (`tools/build.sh:312`); `flash.sh` defaults to `boot-mainline119probe.img` (`tools/flash.sh:9`).
- Patches that do not apply are skipped with a message, not an error (`tools/build.sh:368`). There are two `0003-*` patches.
- `build.sh` edits tracked files in place (`sed -i` on `rootfs/init.c:321` and `kernel/config/t2s.fragment`).
- v126 release notes: repo and author-worktree copies of the 0100 patch "have diverged and resync is pending verification". The source may not reproduce the released image.
- The compiled `.ko` files under `tools/` are prebuilt for the author's kernel; `pushroot.sh` installs them.

## (b) Boot method

**Mechanism ("s21stub")**
- `pack.py` replaces only the kernel section of a stock Android boot image with `[stub padded to 2 MiB][mainline Image][DTB]`; ramdisk, dtb section, cmdline, SEANDROIDENFORCE tail are carried over (`bootloader/pack.py:4` docstring, `:12`, `:43`).
- S-Boot/LK loads it as if it were the stock kernel. The stub has an arm64 Image header (`bootloader/stub.S` head), writes pstore, draws on the framebuffer, waits 3000 ms, then in mainline mode copies Image and DTB to new addresses (`bootloader/stub.c:259-269`) and jumps with x0 = **its own DTB**, x1-x3 = 0 (`bootloader/stub.S:47-55`).
- **Stock DTB/DTBO are not used by the mainline kernel.** LK still loads its stock DT (DTS header: x0 at entry = 0x8b080000, the stock DTB) and it is discarded. The repo's DTB carries its own memory and reserved-memory nodes for that reason (DTS header "DELIVERY"). `dtbo` and `vendor_boot` are not written (`docs/PARTITIONS.md:54-62`).
- Position-independent stub; LK load address varies per boot (DTS header).

**Display inheritance**
- LK lights the panel and leaves DECON enabled with the hardware trigger masked. The stub clears TRIG_CON (0x19f00030) bit 4 and leaves it cleared (`bootloader/stub.c:159-160,222-225`; DTS header).
- Framebuffer at 0xfa000000, 1080x2400, stride 4320, a8r8g8b8 (`bootloader/stub.c:6-9`; DTS:189-197). Kernel binds simple-framebuffer, then the custom scanout driver (section (g)).
- No mainline DECON/DSIM/panel init exists: panel power-on, clocks and DSIM PHY stay as LK left them. `clk_ignore_unused pd_ignore_unused` (DTS:184).

**Partitions**
- Raw-written: `boot` only (`README.md:124`; `docs/PARTITIONS.md:45-52`; 64 MiB). `cache` is used as a boot-image store via file copies; `userdata` holds the rootfs image via file operations.
- `rootfs.sh.in:14-15` hard-codes `/dev/sda34` as userdata; v126 notes say `dd ... of=/dev/sda13`. These are GPT indexes, not labels. Verify labels on p3s.

**Android, root, unlock**
- Android userdata (F2FS) must stay: the persistent root is a loop image inside it (`rootfs/rootfs.sh.in:10-27`). Android also remains the flashing environment.
- `tools/flash.sh:22,24` uses `adb shell su -c dd`, so **root (Magisk) is required** for the scripted path. S21md 14 also documents an on-phone swap via a Magisk module (needs Magisk 27+).
- **Bootloader unlock is never stated as a step.** Inferred as required: the repacked image leaves the AVB hash descriptor stale (`bootloader/pack.py:92,104`). `docs/PROJECT_STATUS.md` around lines 984-1016 mentions the device's unlocked/orange verified-boot state.
- `README.md:44` says `fastboot flash boot bootlinux.img`. Samsung phones normally have no fastboot (general knowledge); treat that line as wrong for this device.

**Recovery**
- Linux boots: USB NIC `root@192.0.2.2` and ACM serial; reflash a known-good image (`docs/build-and-flash.md:81-83`). Passwords root/root, alarm/alarm, root SSH with password enabled (`rootfs/rootfs.sh.in` sshd_config block; `tools/flash.sh`).
- Image does not boot: "download mode + `go.sh`" (S21md 14.3, around line 2727-2738). `go.sh` is **not in the repo**, and power loss mid-write recovery is marked untested. So a download-mode recovery procedure is effectively undocumented. Prepare Odin/Heimdall plus the exact G998B stock firmware yourself.
- A hung image needs a hard reset (hold power); `oops=panic` is set (S21md around line 2220; DTS:184).
- "Known-good fallbacks in `artifacts/`" (`docs/build-and-flash.md:69-71`) are gitignored and not shipped.

## (c) Board-specific (t2s) versus SoC-generic

"t2s wiring" below means: **re-derive from the p3s stock DT/DTBO**. I assert nothing about actual p3s values.

### DTS, node by node

| Node (DTS line) | t2s-specific content | For p3s |
|---|---|---|
| `model`/`compatible` (163) | G996B / `samsung,t2s` | change |
| `chosen/framebuffer@fa000000` (186-199) | 1080x2400, stride 4320 | resolution, stride, size (0xa00000 too small for 1440x3200) |
| `bootargs` (184) | firmware path, masked services | mostly carries |
| `memory@*` (213-250) | 8 GB, 7 banks from iomem | **rebuild from p3s iomem** |
| `reserved-memory` (cp/abox/el2/ramoops/fb/ufs/wifi, ~300-430) | addresses from t2s iomem; `el2_earlymem` 0x9a4a39000 size 0x5b5c7000; ramoops (360); fb pool (418-421, 96 MiB) | **rebuild**; enlarge fb pool |
| `g3d-regions`, `aud-regions`, `dp-regions`, `open-region` (~2595-2660, 2618) | derived from the t2s RAM layout (g3d); SFR windows (aud, dp) | g3d list must be regenerated; SFR windows likely carry |
| `gpio-keys-polled` (851-870) | gpa0-3/4 | verify |
| hall switches (899-920) | gpa3-6, gpa0-2 | verify |
| `backlight@19ec0000` (925) | DSIM address generic; driver table is panel-specific | driver change |
| pinctrl groups (932-1710) | controller bases/banks look SoC-level; the pin groups are board wiring | keep controllers, re-check every group (tsp, nfc, key, hall, torch, flash, amps, SPI7, BT, camera MCLK) |
| ACPM child LDOs (1770-1805) | S2MPS23 LDO25 = sensorhub, LDO26 = NFC pvdd, LDO24 = fingerprint | verify LDO map |
| `usi@105700c0`/`i2c@10570000` (1818-) | MAX77705 bus: PMIC 0x66, charger 0x69, FG 0x36, MUIC 0x25; IRQ gpa1-6 (DTS:2058-2105) | verify bus, address, IRQ, chip |
| `i2c@105b0000` + `pn547@2b` (1847-1885) | NFC, gpg0-1 en, gpp13-1 fw, gpa1-2 irq, gpa4-1 clk_req | verify; NFC chip and RF config may differ |
| `i2c@10550000` + `cs40l25a@40` (1886-1920) | haptics, reset gpg0-0, irq gpm18-0 | verify |
| `i2c@105d0000` + `touchscreen@48` (1924-1995) | `slsi,slsi_ts`, IRQ gpa1-0, `project_name "t2"`, `firmware_name "y792_t2.bin"` (1964-1965), max_coords, afe_base, area sizes | **replace** with p3s touch data; also S Pen digitizer node (absent) |
| `i2c@10560000` + `s2dos05@60` (1996-2045) | tsp_io 1.8 V, tsp_avdd 3.0 V | verify PMIC and voltages; wrong rail voltage is a hardware risk |
| `battery` (2049-) | 4800 mAh (2051), 4.42 V | change (p3s is larger) |
| `fuel-gauge@36` (2087-2090) | rsns 5000 uOhm | verify sense resistor |
| `hsi2c_38` S2MPB02 torch (~2206-2228) | gpg0-4, gpb5-3 | verify |
| `hsi2c_40` + camera MCLK (~2230-2240) | S5K3J1 front sensor experiment | replace; cameras not working anyway |
| `i2c@11f10000` + 2x `cs35l41` (2256-2290) | reset gpb1-0 / gpb1-3, boost values "UNVERIFIED typical" (~2523), dummy IRQ SPI 600 | verify; wrong boost inductor/cap values are a speaker/amp risk |
| `spi2`/`qbtspi` + `qbt2000` (2316-2355, 2499-2515) | QBT2608 optical, `modelinfo "G99X"` (2505), gpa1-1/1-3, LDO24; SPI disabled | p3s sensor type likely differs; not working on t2s either |
| `spi7` + `sensorhub@0` BCM4773 (2356-2410) | GPIOs, `ssp-*-position`, ap-rev | verify; not working on t2s |
| `sound`/abox audio (2416-2600) | amp pair and ordering; ABOX itself SoC-level | machine wiring verify |
| `uart1`/bluetooth (2717-2765) | `brcm,bcm4345c5`, **hard-coded BD address** (2745), gpa2-3 host wake, gpm8-0 shutdown, gpp14-0 wake, 2 Mbaud | change; remove the author's MAC |
| `wl-reg-on-hog` (2776-2784) | gpp12-2 (commented "assumed WL_REG_ON") | verify |
| `pcie@113b0000` (2799-2830) | PERST gpf0-1, CLKREQ gpf0-0, Gen1 x1 | controller generic; PERST sequence and link speed depend on chip |
| `displayport` (2676-2710) | three GPIOs (2696-2698) | verify (section (h)) |
| GPU, OPP, scanout (2832-2920) | SoC-level | GPU carries; scanout needs resolution/refresh work |

**Likely SoC-generic (carries unchanged, subject to the memory map):** CPUs/idle states, PSCI (hvc), GICv3, timer (26 MHz), UART0 block, UFS node and `drivers/ufs` host driver (the `ufs,pmd-attr-*` and `evt-ver` values should be checked), USB DWC3 + USB2 PHY node (charger phandle aside), watchdogs, reboot/poweroff, PMU syscons, ACPM mailbox and RTC, CMU_PERIC0, SysMMUs, ABOX cores, Mali-G78 node and OPPs, TEEGris IRQs, VTS SLIF (DMIC wiring aside).

### Drivers and code with t2s assumptions
- `bootloader/stub.c:6-9` FB 1080x2400/4320; `:13` pstore; `bootloader/stub.S:35` stack at 0x8f040000. DECON window/DPP use is what LK set up on t2s.
- `tools/device-tests/fbtest.S` assumes 1080 px rows.
- Scanout (`drivers/gpu/drm/exynos2100/exynos2100_scanout.c` via 0100): `W 1080`/`H 2400` (0100:2703-2704); DSC PPS `seq_pps_slice` for 1080x2400, slice 540x120 (0100:2977, comment at :2974-2976 area); modes 60/120 only via DCS 0x60 write; `max_width 1920` / `max_height H` (0100:3711-3713); boot fb cap 16 MiB (0100:3697); DECON window 2 and DPP DMA1 from LK setup.
- Panel backlight `kernel/drivers/display-backlight/t2s_s6e3fab_bl.c:69-70`: 256-entry DBV table from vendor `unbound2_a3_s0` (S6E3FAB). A p3s panel (LTPO, different DDIC; verify) needs its own DCS sequences, PPS, brightness table and refresh handling. Sending the t2s sequences to another DDIC is a risk; disable these two drivers for first bring-up.
- `exynos-s2mpu.c` (0100:121867-): hard-codes `{0xfa000000, 0x4000000}` (0100:122155; 64 MiB, although the DTS pool is now 96 MiB) and consumes the DTS region lists.
- Wi-Fi: `pcie-t2s-wifi.c` (0100:44999-) is written for ep-ver 0x4375; its comment notes the vendor waits differently for 0x4389 (0100:45283). brcmfmac additions cover only chip 0x4375 (0100:44469-44554, FW entry 43752 at :44502). A BCM4389 would need new chip IDs, firmware mapping and possibly more; I did not check upstream brcmfmac support.
- Bluetooth: `hci_bcm` small patch plus DT; firmware name follows the chip.
- Fuel gauge (0100:46708-): cycle-count /10 and time-to-full estimate keyed on `maxim,max77705-battery`.
- Audio: `kernel/drivers/sound/t2s-audio-machine.c:3,88` (card "Samsung Galaxy S21+", two CS35L41 on UAIF2), `t2s-abox-bypass/sram_blob.h`.
- Touch: `drivers/input/sec_input/slsi/*` (0100:31838-) Samsung SLSI touch; p3s controller unverified.
- Haptics `cs40l2x`, sensorhub BCM477x (embeds `bbd_patch_file_unbound_r.h` / `r9s` firmware hex), NFC RF config (patch 0301, stock t2s RF blocks: **do not reuse RF tuning blindly**).
- **`tools/build.sh` is not board-neutral.** It hard-codes the v113 DTS path (`:481`) and exits FATAL unless `DRM_EXYNOS2100_SCANOUT`, `INPUT_CS40L2X`, `SND_SOC_CS35L41_I2C` (plus DRM, panfrost, UDL, EXYNOS_IOMMU) are `=y` (around `:455-462`) and the DTB contains `t2s,s2mps23-keys` and `t2s,s6e3fab-backlight` (end of script, before the pack step at `:510-511`). A first p3s build with scanout, backlight or amps disabled needs these checks edited. It also copies every `kernel/drivers/` file into the tree; where a file exists both in 0100 and in `kernel/drivers/`, the later `cp` wins.
- `tools/flash.sh` and `pushroot.sh` carry image names, `/home/<user>` paths and t2s module names but little board logic.

### Patch list

| Patch | Scope |
|---|---|
| 0001 pinctrl exynos2100, 0002 watchdog, 0003 acpm exynos2100, 0005 smp park, 0008 acpm DVFS, 0304 peric0 USI02 clocks, 0305 tzdev wiring | SoC-generic |
| 0003 max77705 rev2 regmap irq, 0004 max77705 shared irq | chip-specific (same only if p3s uses MAX77705) |
| 0006, 0007 cs35l41 | codec-specific |
| 0200 scanout pendlist | SoC driver (which itself is resolution-bound) |
| 0300, 0301, 0302 nxp-nci | NFC chip/board; 0301 writes t2s RF settings |
| 0303 s2mpu clkreq log | debug, tied to NFC clk_req |
| 0100 in-tree delta | mixed, see below |

Classification is from patch names and the material above; the small patches were not reviewed line by line.

**0100 diffstat summary**: 355 files, almost all additions. Largest areas: Samsung ABOX audio (`sound/soc/samsung/abox/`), SSP sensorhub with firmware hex (`drivers/sensorhub/brcm/`), `sec_input` touch, CS40L2X haptics, t2s scanout/DP/PCIe/UFS/S2MPU drivers, small edits to panfrost, brcmfmac, max17042, pl330, soc-dapm. It also carries stray `.orig_remove`, `.bak`, `.preslogmap`, `.panic_bak` files.

## (d) References to p3s and other models; `kernel/cpif-p3s`

Grep terms (case-insensitive): p3s, o1s, g998, g991, ultra, hubble, s6e3ha, wacom, 4389.

- **`kernel/cpif-p3s/`** (34 files, added by the newest commit `46e6a906`, "modem: add p3s-cpif port, t2s_cp_smc shim and tzdev build fixes"). An out-of-tree port of Samsung's vendor cpif modem driver for the S5123 (`kernel/cpif-p3s/README.md`). `p3s_board.c:3-10` says every value came from the **G998BXXSIHYK1** stock DTB and DTBO board revisions 0x16-0x20. So someone extracted and apparently ran it on a p3s: the README claims three points were "found on hardware" and mentions a `p3s-modem` tool. The tool is not in the repo, the origin and author of the port are **not stated**, and `tools/build.sh` does not build it (no `cpif` match).
- **Incomplete as committed**: `kernel/cpif-p3s/Kbuild` lists `modem_main.o modem_ctrl.o modem_ctrl_s5000ap.o modem_io_device.o modem_utils.o`, and the sources include `modem_prj.h`, `modem_utils.h`, `modem_v1.h`, `modem_ctrl.h`, `modem_notifier.h`. No `modem_*` file is in the directory; `git check-ignore` shows `.gitignore:23` `modem*` would exclude them. These have to come from the author or be re-ported from the vendor kernel.
- Its reserved-memory bases/sizes (rmem 0x880000000/0xd800000, rmem1 0x890000000/0xa000000, `p3s_board.c:38-52`), SPI 476/477 and ap2cp 0x14020000 (`:151-153`) match the t2s live-DT values in `docs/MODEM.md` and the DTS carve-outs. A useful hint that the two boards share modem plumbing.
- `docs/MODEM.md` (M1/M2 sections): points to `PhialsBasement/s21-modem` (p3s, downstream kernel) for userspace.
- `docs/AUDIO_STATUS.md:156-161`: cites PhialsBasement/s21-modem and an "omnipha p3s audit".
- `docs/DP_OUT.md:148-149`: "check p3s downstream kernel (linux-samsung-p3s) MUIC handling".
- `docs/PROJECT_STATUS.md:196`: borrows from `z3s-mainline-linux` (S20 Ultra).
- `4389`: only the PCIe driver comment (0100:45283) and hex noise in firmware arrays.
- `wacom`: only vendor notifier/sec_class definitions in 0100 (e.g. :28545-28561). **No S Pen driver.**
- `ultra` otherwise: NTAG "Ultralight" and a camera-gyro constant. No `o1s`, `g991`, `hubble`, `s6e3ha` hits in the tree apart from possible binary-hex noise.
- History limit: the clone is depth 1, so history was not grepped. I only read the 40 newest commit subjects; none names p3s apart from the cpif commit.

## (e) Risks and brick warnings

Author's statements:
- "Only ever write the `boot` partition. Writing S-Boot, PIT, modem, or efs will brick the device." (`README.md:124-125`)
- Never raw-write `efs`, `sec_efs` (IMEI; unrecoverable), keystorage, keyrefuge, vbmeta*, bootloader LUNs sdb-sde, optics (`docs/PARTITIONS.md:54-62`). Commit `d4dc2725` mentions dropping an "optics incident note"; `ae9e0d63` mentions a mkfs mistake on optics.
- Run `lsblk -o NAME,SIZE,PARTLABEL` before any write (`docs/PARTITIONS.md:64-73`).
- No guessed MMIO or speculative register writes; earlier probing caused panics (S21md "Non-negotiable workflow" section, ~lines 55-66).
- MMIO to unpowered/unmapped blocks hangs the SoC (DP PHY before PMU isolation release killed the phone 3 times, `docs/DP_OUT.md:247-249`).
- Wrong or malformed MUIC opcodes rebooted Android (`docs/DP_OUT.md:200-201,221-223`).
- A non-booting image strands the phone on the PC/download-mode path (S21md 14.3).

Additional port-specific risks (my assessment, not the author's):
- Regulator voltages, charger limits (rootfs sets 2 A input / 3 A charge: `rootfs/rootfs.sh.in` fastcharge units), amp boost values, panel DCS tables and NFC RF blocks are t2s values applied to real hardware.
- Booting with the t2s memory map may write into regions the p3s hypervisor protects.
- Tripping Knox and losing data on unlock are standard Samsung consequences; the repo does not discuss them.
- Poweroff and ACPM PMIC drivers write PMIC registers; verify PMIC identity on p3s.

## (f) Licence and blobs

- `LICENSE` is the Linux kernel GPL-2.0 licence text; `README.md:136-141` says kernel/driver code is GPL-2.0 and docs share it. GitHub reports `NOASSERTION`. Sources mostly carry GPL-2.0 SPDX tags; `bootloader/stub.c`, `bootloader/pack.py`, `rootfs/init.c` have none.
- **Mismatch with "no proprietary firmware"** (`README.md:17-21`): the repo commits `kernel/drivers/misc/tzdev/startup.tzar` (6 MB), `tools/tee-runtime.tgz` (13 MB, TEE trustlets), `tools/android-root.tgz` (bionic libs and stock `lhd`), sensorhub firmware as hex inside 0100, and prebuilt binaries. Redistribution rights for these are doubtful (my judgement). Do not copy them into a p3s fork; they are also t2s-build specific.
- `mesa/mesa-g78.tgz` is committed although `mesa/README.md` says it lives in `artifacts/`.
- Releases: v119, v123, v124, v125, v126 (latest, 2026-12-14); assets `bootlinux.img` + sha256. Repo: 3 stars, 0 forks, created 2026-12-07. The repo is newer than releases (DVFS etc. after v126, camera and modem work).

## (g) Display stack as seen by userspace (for Arch Linux ARM + niri)

**Devices**
- `exynos2100-scanout` (0100:3348, :3823): KMS driver, `DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC` (0100:3344). No render node of its own (no DRIVER_RENDER).
- `panfrost`: render node (`renderD128`), Mali-G78.
- `simpledrm`: `CONFIG_DRM_SIMPLEDRM=y` (`kernel/config/t2s-scanout.fragment`) and the simple-framebuffer node is still in the DTS. The repo reports `/dev/dri/card0..2` + `renderD128` (`docs/PROJECT_STATUS.md:526-527`). I infer the three are simpledrm, scanout, panfrost; I saw no code in the scanout driver that removes simpledrm. **niri/Smithay must be pointed at the scanout card** (card numbers are not stable); or drop simpledrm after bring-up.
- Module parameter `pad_pitch` (default on) rounds dumb-buffer width to 64 px for Mali (0100:3325-3341).

**KMS capabilities (internal panel)**
- One CRTC via `drm_simple_display_pipe` + DSI connector (0100:3721-3730). **Primary plane only**: no cursor, no overlay, no gamma/CTM seen.
- Format **XRGB8888 only** (0100:3354); atomic check rejects pitch not multiple of 4, width under 1080, height under 2400, or addresses above 4 GiB (0100:~3166-3180).
- No explicit modifier list (NULL passed); linear only in practice. I did not check what the 7.3 core advertises for `ADDFB2_MODIFIERS` in that case.
- Vblank/page-flip: real interrupts (frame start SPI 250, frame done SPI 249, DTS scanout node). Flip events are queued and sent only when the buffer is latched (`kernel/patches/0200-scanout-pendlist.patch`, up to 16 queued). No async flips seen.
- Modes: 60 and 120 (the 120 mode is the 60 mode with doubled clock; the switch is a DCS 0x60 write from a work item, 0100 refresh code ~:3050-3080 and patch header).
- Suspend/blank sends the full panel sleep/on DCS sequences (README display row).

**Buffers and kmsro**
- Scanout memory is the 96 MiB carveout at 0xfa000000 (DTS:418-421), allocated contiguous through GEM-DMA. About 16 MiB per 1080x2400 buffer after order rounding (DTS:414-417), so about 6 buffers, shared with DP.
- The scanout has no IOMMU for DECON0, so non-contiguous Panfrost-allocated dmabufs should fail PRIME import (my inference from GEM-DMA helper behaviour, not tested). Allocation must happen on the KMS device (dumb/GBM via Mesa **kmsro**) and be imported into Panfrost. Smithay's allocator/render-device selection must follow that path.
- Stock Mesa has no G78 model (llvmpipe fallback) (`mesa/README.md`). `rootfs.sh.in:130-135` writes `~alarm/.config/environment.d/mesa-g78.conf` with `LD_LIBRARY_PATH`, `LIBGL_DRIVERS_PATH`, `GBM_BACKENDS_PATH`, `__EGL_VENDOR_LIBRARY_FILENAMES` pointing at `/opt/mesa-g78`. **environment.d reaches systemd user services only**; niri started from a TTY shell would not get them (niri-session would, if run as a user unit; not tested). A global override once broke gnome-shell (S21md ~:1644).
- The G78 tilebuffer parameters are copied from G57 and unverified (`mesa/README.md`). Alternative: build current Mesa yourself with the same patch.
- `gpu-profile.service` and `t2s-cpufreq.service` also pin the GPU clock; devfreq transitions stall frames (README GPU row).

**Mutter-specific items**
- No mutter env var or udev tag in rootfs/tools. The workarounds are kernel-side: truthful flip events (buffer-age damage), DP pitch handling for mutter reallocations, pool enlargement because mutter's dumb allocations exhausted 64 MiB (`docs/DP_OUT.md:345-346`). The rootfs installs no desktop.
- Note: GNOME-side GPU use is inconsistent in the docs. README says kmsro compositing works; `docs/DP_OUT.md:395-396` (2026-12-09) reports ~15-20 fps window drag from "CPU software rendering of dumb buffers"; S21md:30 (10-23) says the labwc session was the proven accelerated path, not GNOME Shell.

**wlroots evidence relevant to another compositor** (S21md:23-33 and ~1699-1716; dated, partly on simpledrm before the native driver)
- cage/wlroots worked with `seatd` + `LIBSEAT_BACKEND=seatd` (that libseat had no builtin backend) and `WLR_DRM_DEVICES=card0 WLR_RENDER_DRM_DEVICE=renderD128 WLR_RENDERER=gles2`.
- Linear dmabuf import into Mali needs 64-byte aligned pitch (4320 failed, 4352 worked). For 1440 px, 5760 bytes is 64-aligned.
- A labwc session with Panfrost and touch input worked (S21md:29-30).
- Arch provides logind, so seatd is optional there.
- **niri has not been tried anywhere in the repo.** Things to watch: card selection with three DRM cards, XRGB8888-only primary (Smithay may prefer ARGB8888), no cursor plane, G78 Mesa override, and pool size.

## (h) DisplayPort alt mode over USB-C

`docs/DP_OUT.md` is a chronological log; early "parked/blocked" entries are superseded. End state as of 2026-12-09: **works with one dock and one monitor, with serious caveats.** README:67 claims working.

**Chain**
1. **PD / alt mode** (MUIC): MAX77705 at I2C 0x25, IRQ gpa1-6 plus 100 ms poll. Firmware runs CC/PD; the AP drives an opcode mailbox. Required: clear CTRLREG3 `lock_error_en`; select PDO1; `SET_ALTERNATEMODE` payload 0x03; VDM Discover Identity, SVIDs, Modes, Enter, DP Status, Configure **pin assignment D** (`docs/DP_OUT.md:225-245`). The driver reports "connected" as soon as `contract_done` is set, which happens at **PS_RDY**, before and regardless of DP alt-mode entry (MUIC:520-525, :663-665). By the code, a plain PD charger would therefore read as a connected DP-1 whenever userspace re-probes connectors, though no hotplug event is sent for it (inference, not tested).
2. **Combo PHY** (gen2-v4): PMU isolation release at PMU 0x15860000+0x730 first (any access before it hangs the bus), then LCPLL, lane mux CMN00B8/B9 by orientation, PCS lane map (`docs/DP_OUT.md:247-269`).
3. **AUX / EDID**: mux GPIOs; `pn_inv = sbu_sel XOR usb_dir` (DPdrv:2920-2947); EDID by I2C-over-AUX with a 1-byte-shift compensation for the test dock (DPdrv:336-352).
4. **Training**: max 2 lanes (DPdrv:1182-1183), HBR2 then HBR then RBR, TPS1/TPS4 with vendor tune table (DPdrv:1168-1350).
5. **Scanout**: DECON2 + DPP2, routed to DPIF/SST1. DPP2 takes a **physical** address (no IOMMU path used), AFBC off, XRGB8888 (`docs/DP_OUT.md:316-328`). Sequence: DPdrv:2723-2766.
6. **DRM**: second CRTC (manual, not simple pipe), one primary plane, encoder and DisplayPort connector **on the same `exynos2100-scanout` DRM device** (0100:3732-3762). Glue to DPdrv/MUIC through weak symbols.

**Modes:** 1920x1080 only, roughly 60 Hz. EDID modes other than 1920x1080 with 100-200 MHz clock are dropped (0100:~3590-3600); the programmed timing is fixed 1080p60 (DPdrv:1984-1987, :2464). The 100-200 MHz filter can also pass a 1080p72 EDID mode (the test monitor had one, `docs/DP_OUT.md:271-273`) which the hardware would still drive as 60. If no EDID is cached (first probe), a synthetic CVT 1080p60 mode is offered. Atomic check enforces 1920x1080 (0100:3427).

**What a second output looks like to niri**
- Hotplug: `drm_sysfs_hotplug_event` (udev), triggered by `t2s_muic_dp_notify()` at two places only: in the alt-mode flow (MUIC:468) and on CC detach (MUIC:561). `detect()` returns `contract_done`, which is cleared on CC detach (MUIC:553-561), so unplug is reported. The connector exists from boot, shown disconnected.
- Enable: the commit returns at once; training and modeset run in a **delayed work 3 s later** (0100:~3452). Until trained, flip events complete immediately (0100:~3481-3490), so a compositor can spin unthrottled for ~3 s. **A training failure is only logged**; userspace still sees an enabled output.
- Vblank: a 16 ms hrtimer (62.5 Hz), not the DECON2 frame interrupt (0100:3393-3407). Expect drift and tearing against the real ~59.86-60 Hz output.
- Flips write the DPP2 shadow base directly (DPdrv `t2s_dp_ext_set_fb`, ~:3291-3312), so tearing behaviour is unverified.
- Buffers come from the shared 96 MiB pool.
- niri's per-output CRTC model fits (separate CRTC and connector); untested.

**Known bugs and caveats**
- Training EQ sometimes stuck (status 0x11) after replugs; power-cycle monitor, replug, flip the plug, or reboot (`docs/DP_OUT.md:388-390`; README:67).
- Unplugging the dock can wedge a DP-1 commit (`flip_done timed out`); reboot (README:67).
- Making DP-1 primary in GNOME Settings hangs the kernel (disable-path commit), stack not captured (`docs/DP_OUT.md:397-400`). niri will exercise disable paths on hotplug.
- Dock must have its own PSU (`docs/DP_OUT.md:228-229`).
- MUIC opcode replies take 1-2 s.
- HPD stays 0 in DP Status even when trained (dock quirk, `docs/DP_OUT.md:273-274`); HPD IRQ is not used.
- PHY alt-mode testing used `role=host` for VBUS and needed the USB serial holder killed (`docs/DP_OUT.md:98-101,111-119`). DP/dock use therefore competes with the USB-gadget recovery link.
- Calling mux_on from `get_modes` context hangs (`docs/DP_OUT.md:335-336`).
- Tested with one monitor (Samsung C24F390) and one dock. Direct USB-C to DP cables, pin C/E sinks and 4-lane are untested.
- A DECON2 test-framebuffer path at pool+0x2000000 exists (DPdrv:2212-2225), so anything using the debugfs triggers writes into the shared pool.
- `CONFIG_DRM_UDL=y` (DisplayLink over USB host) is the fallback (`kernel/config/t2s-dp.fragment`).

**Board-specific versus SoC-generic**

| Piece | Class |
|---|---|
| `aux-sw-oe` gpp13-3, `sbu-sw-sel` gpp12-0, `usb-dir` gpm17-0 (DTS:2696-2698) and the pn_inv rule | board: verify in p3s DT (`dp,aux_sw_oe` etc.) |
| MUIC I2C bus, address 0x25, IRQ gpa1-6, chip being MAX77705, firmware behaviour, PDO choice | board |
| Orientation-dependent lane mux / PCS map | SoC code, board wiring decides correctness |
| PHY tune levels (vendor table) | possibly board-tuned; check p3s DT/driver |
| fb_scanout carveout address/size, DPP2 base = pool address | board memory map |
| VBUS boost via MAX77705 charger (USB PHY driver) | board |
| DP controller 0x10ab0000, PHY 0x10ae0000, combo 0x10c00000, PMU +0x730, DECON2/DPP2, SysMMUs, CMU offsets, s2mpu dp windows | SoC, likely unchanged |
| Video timing, training code | SoC/driver, unchanged |
| Regulators | none declared for DP in the DTS node |

The DP init also depends on the s2mpu initcall waking HSI0/DPUB (DTS comment on the displayport node; `docs/DP_OUT.md:44-55,72-73`). It also relies on the bootloader having left DPU clocks on.

## Suggested first-boot order for p3s (my recommendation)

1. Collect from the stock p3s: `/proc/iomem`, live DT, partition labels and sizes, boot image; verify download-mode restore works before any write.
2. New DTS: memory/reserved first, minimal nodes (pstore, UFS, USB). Keep scanout, backlight, amps, charger-limit, NFC and DP drivers off.
3. Stub with 1440x3200 (or whatever LK actually leaves in the DPU registers; read it, do not assume) and `--no-fb` fallback. pstore is the first log channel.
4. Then display, touch, power, Wi-Fi, DP.

Open mismatch to resolve before trusting pstore: the stub writes pstore at **0x8f000000** (`bootloader/stub.c:13`) while the DTS node is `ramoops@9a000000` (DTS:360). S21md:2418 and :2678 record `ramoops@8f000000` (256 KiB) from the live t2s data, so the DTS node looks like the odd one out; not resolved here.

## Not verified
- Nothing was built, flashed or booted; all "works" statements are the author's.
- `docs/PROJECT_STATUS.md` (1230 lines), S21md, `docs/AUDIO_STATUS.md` were grepped and sampled, not read in full. `docs/MODEM.md`, `docs/DP_OUT.md` read. `rootfs/init.c` only grepped. Most of the 0100 patch and DPdrv were grepped/sampled. `kernel/patches/000x/03xx` and many config fragments were not reviewed individually.
- Line numbers marked "~" are approximate.
- No p3s hardware facts were checked against external sources.

Absent material (never published): `reference/` (stock kernel, `live.dts`), `go.sh`, the kernel base tree, stepNN scripts, the `p3s-modem` tool. Release images were not downloaded.

## Could not access

- https://api.github.com/repos/jimmycarles9991-glitch/t2s-mainline-linux/commits/e767a4ea70a3992c37ed604157d32f0dfbf9b1e3 (HTTP 422): wanted the pinned kernel base commit. Resolved through torvalds/linux and gregkh/linux instead. Nothing else failed.
