# Linux on the Samsung Galaxy S21 Ultra SM-G998B: sources, status and plan

Compiled 2026-12-23 from research done on 2026-12-22. All research was read-only: nothing was built, flashed or run on a phone. "Works" claims are the project authors' own unless stated otherwise.

**Codenames:** `p3s` is your phone, the S21 Ultra (Exynos 2100). `t2s` is the S21+. `o1s` is the base S21.

**Short names:** **omnipha** is [omnipha/linux-samsung-s21-exynos2100](https://github.com/omnipha/linux-samsung-s21-exynos2100). **unboundsrv** is [papadopouloskyriakos/unboundsrv](https://github.com/papadopouloskyriakos/unboundsrv). **t2s-mainline** is [jimmycarles9991-glitch/t2s-mainline-linux](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux).

## 1. Bottom line

- A mainline Linux 7.3 tree for your exact phone model exists (omnipha). Use it as the base, borrow kernel patches from unboundsrv, and port t2s-mainline display and DisplayPort code last.
- **niri on the phone screen:** the kernel, the screen (through the bootloader's framebuffer), touch and the GPU are reported working by omnipha on one unit. niri itself on this setup is **unproven**, and so is Arch Linux ARM on omnipha.
- **External display over USB-C:** USB host is reported working with unboundsrv's patch, and DisplayPort wiring matches the S21+. **Nobody has shown DisplayPort video on a G998B.**
- **Blocker 1:** the phone must be connected to the computer. Nothing can be checked or flashed without it.
- **Blocker 2:** unlocking the bootloader wipes the phone and permanently trips Knox (Samsung's one-time warranty flag). Android then stops booting while Linux is in the `boot` partition, and the Linux root filesystem overwrites `userdata`, where your apps and files live. This is not dual boot.

## 2. Everything found

**Status key.**

- *Verified* means the authors say they ran it on a G998B; this research did not reproduce it.
- *Reference* means useful to read or copy from, but not run on a G998B.
- *Unproven* means nobody has shown that it works for this purpose.

"Last activity" is the last push unless stated; "n/r" means the notes did not record it. Dates are 2026 unless another year is shown.

### 2.1 Mainline and upstream-oriented trees for Exynos 2100 and relatives

| Link | What it is | Last activity | How we use it | Status |
|---|---|---|---|---|
| [omnipha/linux-samsung-s21-exynos2100](https://github.com/omnipha/linux-samsung-s21-exynos2100) | Linux 7.3 for p3s, with build and flash scripts; see [STATUS.md](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/Documentation/p3s/STATUS.md) | 12-21 | Base | Verified (one unit) |
| [papadopouloskyriakos/unboundsrv](https://github.com/papadopouloskyriakos/unboundsrv), [howto](https://github.com/papadopouloskyriakos/unboundsrv/blob/main/docs/howto.md) | Ubuntu 26.04 server on p3s, on top of omnipha, with 4 patches | 12-21 | Kernel patches and flashing procedure | Verified |
| [maxxponyata-sys/linux-o1s](https://github.com/maxxponyata-sys/linux-o1s) | o1s port as a clean patch series; omnipha's base | 11-14 | Per-driver patches | Reference (o1s) |
| [maxxponyata-sys/u-boot-o1s](https://github.com/maxxponyata-sys/u-boot-o1s) | Second-stage U-Boot run from `recovery` | 11-14 | Board port template | Reference (o1s; booting Linux is described inconsistently) |
| [maxxponyata-sys/exynos2100-pinctrl](https://github.com/maxxponyata-sys/exynos2100-pinctrl) | Pin control patches split out | 11-14 | Cherry-pick | Reference |
| [maxxponyata-sys/exynos2100-acpm](https://github.com/maxxponyata-sys/exynos2100-acpm) | ACPM (power management mailbox) patches | 11-14 | Cherry-pick | Reference |
| [maxxponyata-sys/exynos2100-usb-phy](https://github.com/maxxponyata-sys/exynos2100-usb-phy) | USB PHY patches | 11-14 | Cherry-pick | Reference |
| [maxxponyata-sys/exynos2100-o1s-dts](https://github.com/maxxponyata-sys/exynos2100-o1s-dts) | o1s device tree | 11-14 | Cherry-pick | Reference |
| [maxxponyata-sys/s2mps2x-acpm-regulator](https://github.com/maxxponyata-sys/s2mps2x-acpm-regulator) | Power regulator driver | 11-14 | Already in omnipha | Reference |
| [maxxponyata-sys/panfrost-mali-g78](https://github.com/maxxponyata-sys/panfrost-mali-g78) | Kernel GPU patches | 11-14 | Cherry-pick | Reference |
| [maxxponyata-sys/mesa-panfrost-g78](https://github.com/maxxponyata-sys/mesa-panfrost-g78) | Mesa GPU patches | 11-14 | Cherry-pick | Reference |
| [maxxponyata-sys/s6sy792-touchscreen](https://github.com/maxxponyata-sys/s6sy792-touchscreen) | Touch patches | 11-14 | Cherry-pick | Reference |
| [jimmycarles9991-glitch/t2s-mainline-linux](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux) | S21+ mainline port (kernel 7.3-rc5), audio, DP out, modem module | 12-18 | Display and DP code, ported last | Reference. **Never flash its images on p3s** |
| [Leandro-74/o1s-mainline](https://github.com/Leandro-74/o1s-mainline) | t2s port adapted to o1s, Arch ARM and GNOME | 12-22 | Shows how much retargeting takes | Reference |
| [rguisantos/S21-baremetal](https://github.com/rguisantos/S21-baremetal) | Bare-metal work targeting p3s, boots via Samsung's bootloader (S-Boot) | 12-11 | Hardware notes | Reference (not Linux) |
| [jimmycarles9991-glitch/s21xnu](https://github.com/jimmycarles9991-glitch/s21xnu) | XNU (Apple kernel) on S21+ | 12-06 | Hardware notes | Reference (not Linux) |
| [rguisantos/s21xnu](https://github.com/rguisantos/s21xnu) | Fork of the above | 12-12 | Hardware notes | Reference (README not read) |
| [PhialsBasement/s21-modem](https://github.com/PhialsBasement/s21-modem) | p3s modem userspace and postmarketOS package, on Samsung's (downstream) kernel | 12-07 | Modem userspace later | Verified on a downstream kernel only (author claim) |
| [SalaniLeo/postmarketos-s21plus](https://github.com/SalaniLeo/postmarketos-s21plus) | postmarketOS on t2s with a downstream kernel | 12-01 | Userspace and Mesa ideas | Reference |
| [pulpoff/vibeos](https://github.com/pulpoff/vibeos) | Debian phone OS; S21 support unverified | 12-22 | Possibly userspace | Unproven |
| [Bentlybro/z3s-mainline-linux](https://github.com/Bentlybro/z3s-mainline-linux) | S20 Ultra (Exynos 990) port | 08-18 | Method reference | Reference |
| [N1709/z3s-mainline-linux](https://github.com/N1709/z3s-mainline-linux) | Fork of the above | 08-18 | None seen | Reference |
| [N1709/mainline_kernel_samsung_z3s](https://github.com/N1709/mainline_kernel_samsung_z3s) | Empty repository (checked 2026-12-23) | 09-19 | None | Empty |
| [exynos990-mainline/linux](https://github.com/exynos990-mainline/linux) | Exynos 990 upstreaming tree | 05-18 | Storage and clock patterns | Reference |
| [exynos990-mainline/lk3rd](https://github.com/exynos990-mainline/lk3rd) | Testing bootloader | 06-28 | Possible bootloader route | Unproven for 2100 |
| [exynos990-mainline/u-boot](https://github.com/exynos990-mainline/u-boot) | Exynos 990 U-Boot | 2025-07-29 | Reference | Reference |
| [omnipha/linux-samsung-s20-note20-exynos990](https://github.com/omnipha/linux-samsung-s20-note20-exynos990) | Exynos 990 mainline | 12-20 | Reference | Reference |
| [omnipha/linux-samsung-s10-exynos9820](https://github.com/omnipha/linux-samsung-s10-exynos9820) | S10 on 7.3 | 12-22 | Reference | Reference |
| [exynos9820-mainline/linux](https://github.com/exynos9820-mainline/linux), [exynos9820-mainline/uniLoader](https://github.com/exynos9820-mainline/uniLoader) | Older Exynos 9820 effort | 2024-02, 2023-01 | Low value | Reference |
| [proshiv85-byte/exynos8895-mainline](https://github.com/proshiv85-byte/exynos8895-mainline) | S8+ mainline | 12-22 | Low value | Reference |
| [exynos-linux](https://github.com/exynos-linux) organisation | postmarketOS packaging for Exynos devices | 11-22 (one repo) | Packaging template | Reference |
| [victorpivotto-cloud/r8s-mainline](https://github.com/victorpivotto-cloud/r8s-mainline) | S20 FE mainline | 10-03 | Wi-Fi and PCIe findings | Reference (not reviewed) |
| [pulpoff/linux-r8s](https://github.com/pulpoff/linux-r8s) | S20 FE, 7.2.15 | 12-20 | Low value | Reference (not reviewed) |
| [JeyKul/s22u-mainline](https://github.com/JeyKul/s22u-mainline) | S22 Ultra (Exynos 2200) | 11-29 | Low value | Reference (not reviewed) |
| [bshbsh404/galaxy-s20fe-mainline-linux](https://github.com/bshbsh404/galaxy-s20fe-mainline-linux) | S20 FE port | n/r | None | Reference (not checked) |
| [pulpoff/linux-beyond0lte](https://github.com/pulpoff/linux-beyond0lte), [EithanAsulin/exynos-9825-mainline-linux](https://github.com/EithanAsulin/exynos-9825-mainline-linux), [Redminote11tech/exynos9820-mainline-android](https://github.com/Redminote11tech/exynos9820-mainline-android) | Exynos 9820 and 9825 ports | n/r | None | Reference (resolve, contents not checked) |
| [stormtroopxyz/y2sios](https://github.com/stormtroopxyz/y2sios), [N1709/z3sios](https://github.com/N1709/z3sios) | XNU on Exynos 990 | 10-27, 11-06 | Driver notes | Reference (not Linux) |
| [torvalds/linux, Exynos device trees](https://github.com/torvalds/linux/tree/master/arch/arm64/boot/dts/exynos) | Upstream Linux; has no Exynos 2100 support | 12-22 | Confirms an out-of-tree base is needed | Reference |

### 2.2 Stock (Samsung-derived) kernel sources and device trees

"Downstream" means Samsung's own older kernel line (5.4 and similar), not upstream Linux. These are references for hardware wiring.

| Link | What it is | Last activity | How we use it | Status |
|---|---|---|---|---|
| [andersabra/samsung-p3s-postmarket-port](https://github.com/andersabra/samsung-p3s-postmarket-port) | postmarketOS on p3s with a downstream 5.4 kernel (console, USB network, Wi-Fi) | 10-27 | Second opinion on p3s hardware | Verified on a downstream kernel (AI-assisted, author claim) |
| [exy2100/android_kernel_samsung_universal2100](https://github.com/exy2100/android_kernel_samsung_universal2100) | LineageOS-style fork of Samsung source; [p3s.config](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/configs/samsung/p3s.config), [exynos2100.config](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/configs/samsung/exynos2100.config), [p3s r22 overlay](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/boot/dts/samsung/p3s/p3s_eur_openx_w01_r22.dts) | 07-21 | Primary hardware reference | Reference |
| [mzakharo/android_kernel_samsung_exynos2100](https://github.com/mzakharo/android_kernel_samsung_exynos2100), [3AUDA configs](https://github.com/mzakharo/android_kernel_samsung_exynos2100/tree/3AUDA/arch/arm64/configs) | Early tree, closest to stock seen | 2021-07-12 | Compare p3s with t2s | Reference |
| [Exynos2100-common/android_kernel_samsung_universal2100](https://github.com/Exynos2100-common/android_kernel_samsung_universal2100) | Stock-layout tree | 2024-09-14 | Cross-check | Reference |
| [velpecula exynos2100-dtbo](https://gitlab.com/velpecula/samsung_s5e9840/exynos2100-dtbo) | Device tree overlays only | 12-08 | Small source for p3s overlays | Reference |
| velpecula `android_kernel_samsung_r9s`, `r9s-5.10`, `android_device_samsung_r9s`, `android_device_samsung_exynos2100` (under gitlab.com/velpecula/samsung_s5e9840) | S21 FE and shared trees | n/r | Little | Reference |
| [FlopKernel-Series/flop_exynos2100_kernel](https://github.com/FlopKernel-Series/flop_exynos2100_kernel), [vendor firmware folder](https://github.com/FlopKernel-Series/flop_exynos2100_kernel/tree/floppy-main/build/vboot/vendor/firmware) | Custom Android kernel; carries touch and pen firmware | 11-22 | Firmware files | Reference |
| [FlopKernel-Series/flop_exynos2100_kernel-5.10](https://github.com/FlopKernel-Series/flop_exynos2100_kernel-5.10) | Same on 5.10 | 12-21 | Little | Reference (not inspected) |
| [xfwdrev/android_kernel_samsung_ex2100](https://github.com/xfwdrev/android_kernel_samsung_ex2100) | Newer downstream base | 12-09 | Little | Reference (not inspected) |
| [haridhayal11/android_kernel_samsung_exynos2100](https://github.com/haridhayal11/android_kernel_samsung_exynos2100) | Exynos 2100 kernel | 2024-09-16 | Little | Reference (not inspected) |
| [ProtonKernel/Proton releases](https://github.com/ProtonKernel/Proton/releases) | Custom 5.4 kernel listing p3s | n/r | Evidence that custom kernels run | Reference |
| LeDrew2017, LOS-2100, Exy2100-LOS, FreeRunner4ever, corsicanu, exynos2100, exynos-republic (`...universal2100` kernels); Exy2100-LOS/android_kernel_samsung_p3s; Rosentti/android_kernel_samsung_p3s; Hasajapathirana/android_kernel_samsung_p3s and droidian_kernel_samsung_p3s; dekukamikix/android_kernel_samsung_exynos2100-ultra; Secondarian, Flopster101, linux-on-exynos2100 (`android_kernel_samsung_exynos2100`); sailinggalaxians/kernel-samsung-exynos2100 | Other kernel repos seen in search | 2021 to 2025 | None | Reference (not inspected) |
| [sino-Git379/android_device_samsung_p3s](https://github.com/sino-Git379/android_device_samsung_p3s) | Newest p3s Android device tree; audio mixer, display, sensor configs | 12-06 | Audio and sensor settings | Reference |
| [exy2100/android_device_samsung_universal2100-common](https://github.com/exy2100/android_device_samsung_universal2100-common) | Common device tree, audio and Bluetooth config | 06-21 | Settings | Reference |
| [LeDrew2017/android_device_samsung_p3s](https://github.com/LeDrew2017/android_device_samsung_p3s) | Device tree | 2023-02-15 | Little | Reference |
| [Exynos2100-common/android_device_samsung_p3s](https://github.com/Exynos2100-common/android_device_samsung_p3s), [common tree](https://github.com/Exynos2100-common/android_device_samsung_universal2100-common) | Device trees | 2024-08-26, 2024-12-29 | vbmeta build settings | Reference |
| [Exy2100-LOS/android_device_samsung_p3s](https://github.com/Exy2100-LOS/android_device_samsung_p3s) | Device tree | 2023-10-04 | Little | Reference |
| exynos2100/, ProjectElixir-Devices/, m66ter-sudo/, twrpdtgen/ (all `android_device_samsung_p3s`) | Other device trees | 2023 to 2025 | None | Reference |
| Exynos-2100/android_device_samsung_p3s and android_vendor_samsung_p3s; The-Unbeyond-Team/android_device_samsung_p3s; Keinamvy/local_manifests_p3s | Forks and manifests | 2023 to 2025 | None | Reference (not inspected) |
| ExtremeXT/android_kernel_samsung_ex2100; Exynos-2100/android_kernel_samsung_universal2100; Pandaispro (`...universal2100` fork); ViP3R-KERNELs/android_kernel_samsung_exynos2100 | Forks of the kernel trees | n/r | None | Reference (not inspected) |
| NileshChandekar (fork of unboundsrv), neuroradiology (fork of s21-modem) | Forks of projects above | 12-12, n/r | None | Reference (not inspected) |
| [Rosentti/android_device_samsung_p3s](https://github.com/Rosentti/android_device_samsung_p3s) | **Empty repository** | 2025-09-29 | None | Empty |
| [Rosentti/android_vendor_samsung_p3s](https://github.com/Rosentti/android_vendor_samsung_p3s) | **Empty repository** | n/r | None | Empty |
| [SavedByLight/android_device_samsung_p3s](https://github.com/SavedByLight/android_device_samsung_p3s) | TWRP (custom recovery) tree, work in progress | 2024-07-17 | Possible recovery | Unproven |
| [Exy2100-LOS/twrp_device_samsung_p3s](https://github.com/Exy2100-LOS/twrp_device_samsung_p3s) | TWRP tree | 2023-08-23 | Boot image details | Reference (tree not inspected) |
| [afaneh92/android_device_samsung_p3s](https://github.com/afaneh92/android_device_samsung_p3s) | Docs page only, not a source tree | 2023-12-04 | None | Reference |
| [xfwdrev/android_device_samsung_exynos2100_ofox](https://github.com/xfwdrev/android_device_samsung_exynos2100_ofox) | OrangeFox recovery tree | 07-14 | Possible recovery | Unproven for p3s |
| [Samsung open source, SM-G998B search](https://opensource.samsung.com/uploadSearch?searchValue=SM-G998B) | Official kernel source | n/r | Would be the authoritative source | Not opened (HTTP 403); package names unverified |

### 2.3 Stock firmware dumps, blobs and download tools

| Link | What it is | Last activity | How we use it | Status |
|---|---|---|---|---|
| [tadiphone p3s dumps](https://dumps.tadiphone.dev/dumps/samsung/p3s) | Extracted firmware: builds for Android 12 to 14, plus a Korean model; no One UI 7 build | page shows "2 years" | Device trees, boot layout | Reference |
| [dump XXU3ZUID](https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-12-SP1A.210812.003-G998BXXU3ZUID-release-keys), [XXU3BUKG](https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-12-SP1A.210812.016-G998BXXU3BUKG-release-keys), [XXU8EWF1](https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-13-TP1A.220624.014-G998BXXU8EWF1-release-keys), [XXSBGXED](https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-14-UP1A.231005.007-G998BXXSBGXED-release-keys), [XXSDGXI5](https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-14-UP1A.231005.007-G998BXXSDGXI5-release-keys), [G998N GXGJ](https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sksx-user-14-UP1A.231005.007-G998NKSS6GXGJ-release-keys) | Individual dump branches | n/r | Per-build reference | Reference (do not flash from these) |
| [thenoobdevs2024 G998B dump](https://gitlab.com/thenoobdevs2024/android_dump_samsung_p3s_G998B_SB) | Android 11 full dump | 2024-07-14 | Firmware file list | Reference |
| [LeDrew2017/proprietary_vendor_samsung_p3s](https://github.com/LeDrew2017/proprietary_vendor_samsung_p3s), [common](https://github.com/LeDrew2017/proprietary_vendor_samsung_universal2100-common) | Wi-Fi, Bluetooth, audio, haptic, UWB and NFC files | 2023-02-10 | Firmware reference (prefer your own phone) | Reference |
| [exy2100/proprietary_vendor_samsung_universal2100-common](https://github.com/exy2100/proprietary_vendor_samsung_universal2100-common) | Includes the audio topology file | 06-21 | Firmware reference | Reference |
| [Exy2100-LOS/android_vendor_samsung_universal2100-common](https://github.com/Exy2100-LOS/android_vendor_samsung_universal2100-common) | Vendor tree with GPS binaries | n/r | GPS reference | Reference |
| [andersabra/firmware-samsung-p3s](https://github.com/andersabra/firmware-samsung-p3s) | Copy of stock Wi-Fi and Bluetooth files (December 2024 patch) | 10-27 | Fallback only | Reference (third-party copy of proprietary files) |
| Exynos2100-common/, Exy2100-LOS/, farsxdev/, Hasajapathirana/ (`android_vendor_samsung_p3s`); exynos2100/proprietary_vendor_samsung_p3s; UN1CA/proprietary_vendor_samsung_exynos2100 | Other vendor trees | 2023 to 09-20 | None | Reference (not inspected) |
| [topjohnwu/samloader-rs](https://github.com/topjohnwu/samloader-rs) (AUR `samloader-rs-bin`) | Downloads firmware from Samsung and flashes | 12-18 | **Recommended** downloader | Unproven on G998B |
| [zacharee/Bifrost](https://github.com/zacharee/Bifrost) (AUR `bifrost-bin`) | Graphical downloader | 12-02 | Alternative | Unproven |
| [ivanmeler/SamFirm_Reborn](https://github.com/ivanmeler/SamFirm_Reborn) | .NET downloader, Windows-oriented, no licence | 08-22 | Not needed | Reference |
| [Azkali/samloader](https://github.com/Azkali/samloader) | Python fork for the new download protocol; needs an IMEI | 06-30 | Alternative | Unproven |
| [samloader/samloader](https://github.com/samloader/samloader) | Original Python tool | Archived | Do not use | Reference |
| [jesec/samfirm.js](https://github.com/jesec/samfirm.js) | TypeScript downloader | 2023-12 | Do not use (403 errors reported) | Reference |
| DNNABI/SamFirmware-Orchestrator, fiendmotormanamplify/Samfirm-Full-Setup, samfirm-reborn/.github, bifrost-csc/.github | **Look like lure or impersonation repos** (judged by name, not audited) | n/r | **Do not download** | Unsafe |
| [Samsung version list for BTU](https://fota-cloud-dn.ospserver.net/firmware/BTU/SM-G998B/version.xml) | Samsung's own list of builds; needs the `Kies2.0_FUS` user agent | latest seen `G998BXXSJHZC2` | Check the newest build | Reference |
| [SamDB SM-G998B](https://samdb.org/model/SM-G998B) | Third-party tracker | n/r | Disagrees with Samsung's list | Reference |

Put your IMEI into no third-party web service. If a tool needs it, it should go only to Samsung's download server.

### 2.4 Flashing, unpacking and boot tools

| Link | What it is | Last activity | How we use it | Status |
|---|---|---|---|---|
| [grimler Heimdall](https://git.sr.ht/~grimler/Heimdall) (Arch `extra/heimdall` 2.2.2) | Flashes single partitions in Samsung's download mode | about 3 months before 12-22 | Flash `boot`; dump partition table (PIT) | Verified: used on a G998B (see safety rules) |
| [topjohnwu/samloader-rs](https://github.com/topjohnwu/samloader-rs) | Flasher as well as downloader | 12-18 | Full stock restore, PIT print and dump | Unproven on G998B |
| [Benjamin-Dobell/Heimdall](https://github.com/Benjamin-Dobell/Heimdall) | Original Heimdall | 2024-08 | Superseded | Reference |
| [JingMatrix/Heimdall](https://github.com/JingMatrix/Heimdall) | Fork | 2025-12 | Alternative | Unproven |
| [Llucs/odin4](https://github.com/Llucs/odin4) | Open reimplementation with a dry-run check | 12-19 | Read-only checks | Unproven |
| AUR `odin4-cli`, [XDA thread](https://forum.xda-developers.com/t/official-samsung-odin-v4-1-2-1-dc05e3ea-for-linux.4453423/) | Leaked closed Samsung binary | frozen | Not recommended | Reference |
| [Samsung-Loki/Thor](https://github.com/Samsung-Loki/Thor) | C# flasher with erase options | Archived, 2025-06 | Avoid | Reference |
| [EsaiJJ/Freyja](https://github.com/EsaiJJ/Freyja) | Flasher, unclear identity | n/r | None | Unproven |
| [rebeeh/exynos-loke-rescue](https://github.com/rebeeh/exynos-loke-rescue) | Download-protocol driver | Archived | Low trust | Unproven |
| [Samsung-Loki/samsung-docs](https://github.com/Samsung-Loki/samsung-docs) | Protocol and partition-table notes | Archived | Background | Reference |
| [Magisk](https://github.com/topjohnwu/Magisk), [install guide](https://topjohnwu.github.io/Magisk/install.html) | Android root and boot image tool (`magiskboot`) | 12-17 | Optional root for backups; unlock and KnoxGuard guidance | Reference |
| [KernelSU guide](https://kernelsu.org/guide/installation.html) | Other root method, harder on Samsung | n/r | Not used | Reference |
| Arch `android-tools` and `dtc` packages | `unpack_bootimg`, `mkbootimg`, `avbtool`, `mkdtboimg`, device tree compiler | current | Inspect and pack images | Reference |
| [cfig/Android_boot_image_editor](https://github.com/cfig/Android_boot_image_editor) | Unpack and repack boot images | 12-21 | Alternative | Reference |
| [LineageOS libufdt](https://github.com/LineageOS/android_system_libufdt), [extract-dtb](https://github.com/PabloCastellano/extract-dtb), [unix3dgforce/lpunpack](https://github.com/unix3dgforce/lpunpack), [LonelyFool/lpunpack_and_lpmake](https://github.com/LonelyFool/lpunpack_and_lpmake), [erofs-utils](https://github.com/erofs/erofs-utils), [sebaubuntu dumpyara](https://github.com/sebaubuntu-python/dumpyara), [AndroidDumps dumpyara](https://github.com/AndroidDumps/dumpyara), [Android-Image-Kitchen](https://github.com/osm0sis/Android-Image-Kitchen) | Unpacking helpers | 2023 to 2026 | As needed | Reference |
| [omnipha p3s-rescue scripts](https://github.com/omnipha/linux-samsung-s21-exynos2100/tree/main/p3s-rescue) | Builds a boot image (header v3) with the device tree inside the kernel; writes only `boot` | 12-21 | Our packaging method | Verified |
| [ivoszbg/uniLoader](https://github.com/ivoszbg/uniLoader) | Small second-stage loader; no 2100 support | 12-19 | Not used | Reference |
| [Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium), [Discord](https://discord.gg/Dx2QgMx7Sv) | UEFI firmware project; no Exynos 2100 package | 12-22 | Not used | Reference |
| [idklelpigeon/AstolfoEFI](https://github.com/idklelpigeon/AstolfoEFI) | UEFI derivative with an Exynos 2100 package | 12-15 | Not used | Unproven |
| [EDK2-ports/edk2-exynos2100](https://github.com/EDK2-ports/edk2-exynos2100) | Empty repository (checked 2026-12-23) | 2025-05-25 | None | Empty |
| [U-Boot exynos-mobile](https://github.com/u-boot/u-boot/blob/master/doc/board/samsung/exynos-mobile.rst) | Upstream generic board | n/r | Not used | Unproven for 2100 |
| [halal-beef/hubble](https://github.com/halal-beef/hubble) | Exynos USB unbrick, only up to Exynos 9830 | 12-19 | Cannot rescue this phone | Reference |
| [exynos-usbdl-docs](https://github.com/halal-beef/exynos-usbdl-docs), [frederic/exynos-usbdl](https://github.com/frederic/exynos-usbdl), [write-up](https://fredericb.info/2020/06/exynos-usbdl-unsigned-code-loader-for-exynos-bootrom.html) | Older boot ROM research and exploit | n/r | Not applicable; risky | Reference |
| [bkerler/sboot_dump](https://github.com/bkerler/sboot_dump), [nitayart/sboot_dump](https://github.com/nitayart/sboot_dump), [oznotes/Pit](https://github.com/oznotes/Pit) | RAM dump and partition-table parsers | 2026-04 (bkerler), others n/r | Analysis only | Reference |
| [Black Hat 2024 paper](https://i.blackhat.com/BH-US-24/Presentations/BH-USA-24-Rossi-AttackingSamsung.pdf), [SSTIC 2024 paper](https://sstic.org/media/SSTIC2024/SSTIC-actes/when_vendor1_meets_vendor2_the_story_of_a_small_bu/SSTIC2024-Article-when_vendor1_meets_vendor2_the_story_of_a_small_bug_chain-rossi-bellom_neveu.pdf), [Quarkslab article](https://blog.quarkslab.com/reverse-engineering-samsung-s6-sboot-part-i.html) | Samsung boot chain research | 2024 and earlier | Background | Reference |

### 2.5 Drivers and patches, by peripheral

| Peripheral | Link | What it is | Last activity | How we use it | Status |
|---|---|---|---|---|---|
| Wi-Fi (BCM4389) | [omnipha brcmfmac pcie.c](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c), [P2P skip patch](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/docs/brcmfmac-bcm4389-skip-p2pdev.patch), [firmware README](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/p3s-rescue/firmware/README.md) | Out-of-tree Broadcom driver changes and firmware mapping | 12-21 | In the base | Verified (6 GHz unreported; P2P off) |
| Wi-Fi fallback | [GrapheneOS-Archive bcmdhd_bcm4389](https://github.com/GrapheneOS-Archive/kernel_google-modules_wlan_bcmdhd_bcm4389) | Pixel vendor driver | 2025-09-03, archived | Fallback | Unproven |
| Wi-Fi comparison | [omamobile/linux-omamobile](https://github.com/omamobile/linux-omamobile) (renamed from derekross/linux-omarchy-mobile), [G78 change](https://github.com/derekross/linux-omarchy-mobile/pull/3) | Pixel kernel that also adds BCM4389 | 12-21 | Compare code | Unproven |
| Wi-Fi upstream reference | [AsahiLinux brcm_hw_ids.h](https://github.com/AsahiLinux/linux/blob/asahi/drivers/net/wireless/broadcom/brcm80211/include/brcm_hw_ids.h) | Has 4388, not 4389 | n/r | Shows mainline gap | Reference |
| Bluetooth | omnipha tree; [t2s-mainline firmware notes](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux) | BCM4389C1 on a serial port with mainline `hci_bcm` | 12-21 | In the base | Verified: powers up and scans; pairing and A2DP audio unproven |
| Panel and backlight (S6E3HAD, 1440x3200) | [stock panel driver](https://github.com/exy2100/android_kernel_samsung_universal2100/tree/lineage-23.2/drivers/video/fbdev/exynos/panel/s6e3had); omnipha `exynos_dsim_bl` | No mainline driver; omnipha uses the bootloader's framebuffer plus its own backlight and re-init driver | 07-21, 12-21 | Keep omnipha's as the only panel owner | Verified (60 Hz, no native display driver) |
| Touch (chip S6SY792; the mainline driver is called `s6sy761`) | [omnipha p3s device tree](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts), [mainline s6sy761.c](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/s6sy761.c) | Patched mainline driver; no firmware load needed | 12-21 | In the base | Verified |
| S Pen (Wacom W9020) | [stock wacom driver](https://github.com/exy2100/android_kernel_samsung_universal2100/tree/lineage-23.2/drivers/input/wacom), [mainline wacom_i2c.c](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/wacom_i2c.c) | Vendor driver; mainline one is generic | 07-21 | Would need porting | Unproven (not wired in any mainline port) |
| GPU kernel (Mali-G78) | [omnipha panfrost_gpu.c](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/drivers/gpu/drm/panfrost/panfrost_gpu.c), [upstream panfrost_gpu.c](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/panfrost/panfrost_gpu.c), [t2s cache-flush notes](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/S21_Exynos2100.md) | Mainline kernel lacks G78 | 12-21 | In the base | Verified (GPU is opt-in; clock limited to 82-130 MHz) |
| GPU userspace (Mesa) | [omnipha Mesa patch](https://github.com/omnipha/linux-samsung-s21-exynos2100/tree/main/p3s-rescue/mesa), [t2s Mesa patch](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/mesa/README.md), [upstream Mesa 26.3.2 pan_model.c](https://gitlab.freedesktop.org/mesa/mesa/-/raw/mesa-26.3.2/src/panfrost/model/pan_model.c), [mirror copy](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/panfrost/model/pan_model.c), [Panfrost docs](https://docs.mesa3d.org/drivers/panfrost.html), [omarchy-mobile PR 8](https://github.com/derekross/omarchy-mobile/pull/8) | Upstream Mesa has no G78 entry (checked up to 26.3.3) | 12-21 | **Required:** rebuild Mesa with the patch | Verified on Debian Mesa 25.0.7; unproven on Arch Mesa |
| DisplayPort out | [t2s DP_OUT.md](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/DP_OUT.md), [t2s dp-out driver](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/main/kernel/drivers/dp-out) | Working prototype on S21+: 1080p60 only, known hangs | 12-18 | Port last | Reference; unproven on p3s |
| DisplayPort entry | unboundsrv patch 0001 | USB 3 host plus DisplayPort mode negotiation; no video code | 12-21 | Apply for dock work | Verified for USB 3; DP entry not retested end to end; no video |
| DisplayPort stock references | [displayport_drv.c](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/drivers/video/fbdev/exynos/dpu30/displayport_drv.c), [exynos2100-dpu.dtsi](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/boot/dts/exynos/vendor/exynos2100-dpu.dtsi), [tensynos (Pixel DP driver)](https://github.com/kerneltoast/android_kernel_google_tensynos) | Vendor controller code | 07-21 | Reference | Reference; Pixel code reuse unverified |
| DisplayLink USB adapters | [mainline udl](https://github.com/torvalds/linux/tree/master/drivers/gpu/drm/udl) (old USB 2.0 adapters), [DisplayLink/evdi](https://github.com/DisplayLink/evdi) (newer ones, plus a proprietary daemon) | Fallback external screen | 12-04 (evdi) | Optional early win | Unproven on p3s; Arch ARM packaging of the daemon unverified |
| USB | omnipha tree; unboundsrv patch 0001 | omnipha: gadget mode, and host mode has enumerated a mass-storage device; USB 2.0 speed only. The patch adds USB 3; a dock with Ethernet reached about 940 Mbit/s (project claim) | 12-21 | Base plus patch | Verified (see the boot bug in section 4) |
| CPU frequency, thermal, watchdog, clock | unboundsrv patches | omnipha has no CPU frequency scaling | 12-21 | Apply | Verified by unboundsrv |
| Audio | [t2s abox2100 driver](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/main/kernel/drivers/abox2100); two CS35L41 speaker amplifiers | Samsung's audio engine (ABOX) | 12-18 | Later | Unproven; no audio on p3s |
| Haptics (CS40L25A) | [t2s haptics config](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/kernel/config/t2s-haptics.fragment) | Vibration motor | 12-18 | Later | Unproven on p3s |
| Modem | [t2s cpif-p3s](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/main/kernel/cpif-p3s), [MODEM.md](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/docs/MODEM.md), unboundsrv `p3s-cpif`, [PhialsBasement/s21-modem](https://github.com/PhialsBasement/s21-modem) | Modem link driver and userspace. The t2s copy is incomplete (source files missing) | 12-18, 12-21 | Later | unboundsrv: modem boots and answers, network registration untested; calls and data unproven on mainline |
| Sensors and GPS | [stock kernel tree](https://github.com/exy2100/android_kernel_samsung_universal2100) (`drivers/sensorhub/brcm/`, `drivers/sensors/`, `drivers/optics/`) | Motion sensors and GPS sit behind a Broadcom sensor hub needing vendor blobs | 07-21 | None | Light sensor verified in omnipha; hub and GPS have no known path |
| Fingerprint | t2s `kernel/drivers/fingerprint`; stock `qbt2000` driver | Qualcomm QBT2608; optical versus ultrasonic is unchecked | 12-18 | None | No known path for real use |
| Cameras | stock `CAMERA_CIS_*` drivers (HM3, HM1, IMX563, 3J1, GH1) | No mainline sensor or image-processor support | 07-21 | None | No known path |
| UWB, NFC, fuel gauge, chargers | [stock sr100.c](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/drivers/uwb/sr100.c), stock NFC and charger drivers | Ultra-wideband, NFC, MAX77705 and PCA9468 charging | 07-21 | Later | Battery, charging and RTC verified in omnipha; UWB claimed by unboundsrv; fast charging and NFC unproven |
| Keel (compositor) | [omnipha/keel](https://github.com/omnipha/keel) | omnipha's phone compositor, a fork of phoc on wlroots (not niri's library) | n/r | Baseline test on the phone | Verified |

### 2.6 Userspace

| Link | What it is | Last activity | How we use it | Status |
|---|---|---|---|---|
| Arch Linux ARM (archlinuxarm.org) | The target distribution | n/r | Root filesystem | Unproven on omnipha (only Debian is built by omnipha; t2s-mainline uses Arch) |
| [niri](https://github.com/niri-wm/niri) (renamed from YaLTeR/niri), [Arch ARM package](https://archlinuxarm.org/packages/aarch64/niri) 26.04-2 | The compositor you want. Has no software-rendering fallback | 12-21 | Target session | **Unproven** on this display setup |
| [niri Getting Started](https://github.com/niri-wm/niri/blob/main/docs/wiki/Getting-Started.md), [outputs](https://github.com/niri-wm/niri/blob/main/docs/wiki/Configuration%3A-Outputs.md), [tty.rs](https://github.com/niri-wm/niri/blob/main/src/backend/tty.rs) | How niri picks the render device | n/r | Configuration | Reference |
| [niri issue 320](https://github.com/niri-wm/niri/issues/320) | Split display and GPU hardware needs an override. Title says PinePhone Pro; the working comment is from a Pinebook Pro with a real display driver | open | Precedent | Reference |
| [niri PR 3180](https://github.com/niri-wm/niri/pull/3180), [PR 3771](https://github.com/niri-wm/niri/pull/3771) | Touchscreen swipe gestures | open | Not available yet | Reference |
| [Smithay gles renderer](https://github.com/Smithay/smithay/blob/master/src/backend/renderer/gles/mod.rs) | niri's graphics library | n/r | Accepts GLES 2.0 | Reference |
| squeekboard 1.43.1 (packaged), [wvkbd](https://github.com/jjsullivan5196/wvkbd) (AUR) | On-screen keyboards | 12-11 (wvkbd) | Typing | Unproven in this combination |
| lisgd (AUR 0.4.0) | Touch gesture daemon | n/r | Fill niri's gesture gap | Unproven |
| waybar, fuzzel, mako, swaylock, swayidle, swaybg, greetd, regreet, gtkgreet, cage, xwayland-satellite, wlr-randr (all packaged for Arch ARM) | Bar, launcher, notifications, lock screen, login, helpers | n/r | Phone shell | Unproven in this combination; test swaylock with SSH available, as an on-screen keyboard on the lock screen is unverified |
| [nura pmaports](https://gitlab.nura.eco/nura/pmaports), [S21 Ultra wiki page](https://wiki.nura.eco/wiki/Samsung_Galaxy_S21_Ultra_(samsung-p3s)), [S21 wiki page](https://wiki.nura.eco/wiki/Samsung_Galaxy_S21_5G_(samsung-o1s)) | postmarketOS (now on nura.eco). No S21 package; the Ultra page says it does not boot | n/r | Background | Reference (Ultra page appears stale) |
| [postmarketos-ui-niri](https://pkgs.postmarketos.org/package/master/postmarketos/x86_64/postmarketos-ui-niri) | postmarketOS niri package | n/r | Config ideas | Reference |

## 3. What works today on the Ultra, and what the S21+ project adds

The omnipha column is self-reported from **one unit**, by a project developed with coding agents. The S21+ column is the t2s-mainline author's claim on an S21+. **None of the S21+ column has been run on an Ultra.**

| Area | omnipha on the Ultra today | What t2s-mainline adds on the S21+ |
|---|---|---|
| Storage and boot | Internal storage works; boots from `boot` | Stub loader; keeps Android data by using a loop-file root filesystem |
| Internal screen | 1440x3200 at 60 Hz through the bootloader's framebuffer (simpledrm), backlight works. No native display driver | Own scanout driver with page-flip interrupts and 60/120 Hz, hard-coded for 1080x2400 |
| Touch | Works | Works (different firmware) |
| S Pen | Not supported | Not applicable (no S Pen) |
| GPU | Works when enabled, with patched kernel and Mesa; low clock | Same approach |
| Wi-Fi and Bluetooth | BCM4389 works; Bluetooth scans, pairing and audio unproven | BCM4375, so the Wi-Fi work does not carry over |
| USB | Device (gadget) mode; host mode has enumerated a storage device; USB 2.0 speed | DisplayLink (`udl`) support; host mode described as partial |
| External display | None | DisplayPort out: 1080p60 with one dock and one monitor, about 15-20 fps window dragging, hangs in some cases |
| Audio | None | Speaker playback works on both amplifiers and Bluetooth audio works (per the t2s README); the microphone is not working yet |
| Battery, clock, light sensor | Work | n/a |
| CPU speed scaling | None (unboundsrv adds it) | Has its own |
| Modem | Not working or not measured (unboundsrv: boots and answers) | Out-of-tree module, incomplete in the repo |
| Suspend, camera, GPS, NFC, fingerprint, haptics | Not working | Haptics and NFC code exist; camera and sensor work not working |

## 4. Plan

Run these in order. Do not start a step until the previous check passes.

| Step | What to do | Check that proves it | Main risk |
|---|---|---|---|
| 1 | Turn off automatic updates and install nothing. Connect the phone. Record model, region code (CSC), bootloader build (`ro.boot.bootloader`), Android and One UI version. Check whether the OEM unlocking toggle is present | Model is exactly SM-G998B, One UI is 7 or older, the toggle is there, and KnoxGuard is not Active or Locked | Unlock is recorded only on build HYK1 (binary I, a bootloader version that can only go up). None is recorded on HZA6 or HZC2 (binary J). The toggle may need up to 7 days online. An update to One UI 8 is reported to remove unlocking |
| 2 | Back up your data off the phone. Download the full stock package (BL, AP, CP, CSC) of the **exact installed build** for your region. A newer package raises the binary permanently when flashed. Keep it and a `boot.img` with checksums | Files are on the computer and checksums verify | Lost data later; a wrong binary cannot be flashed |
| 3 | Test download mode and the flashing tool without writing: enter download mode, print and save the partition table, reboot | The partition table is saved and the phone boots Android normally | Newer updates may change how download mode is entered (single blog source). Turn off Auto Blocker first (need unverified) |
| 4 | Unlock: enable OEM unlocking, hold Vol Up and Vol Down while plugging in USB, long-press Vol Up. Boot Android once more and finish setup online | OEM unlocking is greyed out | **Everything on the phone is wiped. Knox trips permanently during this process (whether at unlock or at the first custom image is unproven)** |
| 5 | **Your decision (optional):** root with Magisk to dump `efs`, `sec_efs` (your IMEI and radio data), `boot`, `vendor_boot`, `dtbo`, `vbmeta`, `recovery`, the partition table, `/sys/firmware/fdt` and `/proc/iomem`. Magisk on Samsung means flashing a patched AP together with BL, CP and CSC. omnipha and unboundsrv only ever write `boot` and do not need this | Dumps exist in two places with checksums; DRAM size and reserved memory regions compared with omnipha's (taken from a 12 GB unit) | This writes the bootloader and wipes again. Without root (or a custom recovery) you have no EFS backup |
| 6 | Build omnipha **commit `4e96a5b7b`** (called v103; it is a build label, not a git tag, so check out by hash), its best-recorded bootable build, with its own Debian root filesystem. Flash only `boot`, write the root filesystem to `userdata` with omnipha's `p3s-flash-rootfs`. **Boot with a cable to the computer and no dock.** That should give device mode but does not guarantee it: if the phone stays silent with nothing on USB, force a restart (Vol Down and Power) and retry, or enter download mode (see the bug below) | Rescue shell answers over USB; system boots to the root filesystem; `heimdall` flash verified by reading back; keel draws on the screen with the GPU | Android data is destroyed. Restore to stock is untested. Your board revision or memory size may differ from the test unit |
| 7 | Replace Debian with an Arch Linux ARM root filesystem in an ext4 image whose filesystem label is `p3s-root`, written over `userdata` (do not rename any partition). Grow the filesystem yourself with `resize2fs` | Boots to Arch, Wi-Fi and SSH work | omnipha has only been built with Debian; the Arch combination is untried |
| 8 | Rebuild the Arch `mesa` package with omnipha's G78 patch. Start `p3s-gpu-init` before any graphical session | `/dev/dri/renderD128` exists and a GLES test names Panfrost on G78, not llvmpipe (software) | The patch was written for Mesa 25.0.7 and may need adjusting |
| 9 | **Gate before niri:** test that graphics buffers (GBM) and EGL work on the screen's card (simpledrm) and end up on the GPU, for example `kmscube -D /dev/dri/card1` (check the card number), or `cage` or `sway` | The test draws on screen using Panfrost | The t2s author once saw `gbm_create_device failed` on simpledrm. If it fails here, niri will fail |
| 10 | Run niri with `debug { render-drm-device "/dev/dri/renderD128" }`. Never point it at the simpledrm card. Add squeekboard or wvkbd | niri shows on the phone screen and touch works | **Unproven.** Without real vertical sync, expect tearing or odd pacing and slow full-screen updates. Fallback: stay on keel or sway, patch niri, or do step 14 earlier |
| 11 | Fix the USB host-role boot bug before any dock is attached: either build commit `b35408fd2` itself (one recorded boot in device mode; carries 21 unmerged commits, including modem work) or cherry-pick only its start-up script change onto `4e96a5b7b` (never built) (see below) | The phone boots to the root filesystem **with a dock attached** | The fix has one recorded boot, in device mode only; the failing case was never retested |
| 12 | Add unboundsrv patch 0001 (USB 3 host, DisplayPort mode entry) and 0002 (CPU frequency and thermal control) | A dock's Ethernet or storage works; CPU frequency changes; logs show DisplayPort mode entry | Whether the patches apply cleanly to your chosen commit is unverified. Entry alone gives no picture |
| 13 | Optional early external screen: a DisplayLink adapter (`udl` for old USB 2.0 ones, `evdi` plus DisplayLink's daemon for newer ones) | A second output appears in niri and shows a picture | Not run on p3s |
| 14 | Native DisplayPort, in this order: (a) port the USB/DP PHY, AUX, monitor identification and link training from t2s `t2s_dp_probe.c` into omnipha's USB PHY and Type-C drivers; (b) add the external picture as a separate DisplayPort-only display device with its own reserved memory; (c) only then merge in the phone panel's driver, keeping omnipha's panel commands | (a) the monitor's identification data is read and the link trains; (b) picture on the monitor; (c) both screens work, including unplugging | Two drivers fighting over the same PHY or Type-C chip; touching unpowered hardware hangs the chip; t2s hangs when DisplayPort is made the primary screen. **No DisplayPort video has ever been shown on a G998B** |

### The host-role boot bug and its fix

If the Type-C controller reports "host" (the phone powering another device, as with a dock) at boot, omnipha's start-up script never loads the internal storage driver. The phone then sits silently in rescue mode with no storage, no USB and, because the root filesystem never mounts, no Wi-Fi. This is visible in the code at v103 and on the main branch; the only logged hang ([issue 255](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/255), open) was on an unmerged build. The phone in that case was cabled to a PC or charger, and why it reported "host" is not explained, so a PC cable is not a guarantee. A dock would be expected to trigger it (inference).

Commit `b35408fd2` removes the condition. It exists only on the branch `feat/cp-ipc-252`, 21 commits ahead of main, with no open pull request. It has one recorded boot, with the port in device mode. Do not combine its change with another commit without expecting to test that combination yourself: for example, "main plus only the init change" has never been built.

A second option is unboundsrv's recipe: omnipha `352f6637c` plus its 4 patches. A third party has run that kernel, but with unboundsrv's own rescue start-up script; `352f6637c` has the same bug if you use omnipha's script.

### Porting notes for step 14

The S21+ panel and the Ultra panel both use display stream compression (DSC). The t2s scanout driver only moves the framebuffer address, so compression should not block the approach, but it has never been run on p3s. The t2s driver is hard-coded for 1080x2400, caps the boot framebuffer at 16 MiB (the Ultra needs 18.4 MB) and needs a larger reserved memory pool placed below 4 GiB. Use the device tree version `v113`, which the t2s build script actually compiles. The DisplayPort control pins are identical on p3s and t2s in the stock device trees, on all 8 p3s board revisions checked.

## 5. Open unknowns, most important first

1. Whether your phone can be unlocked at all, especially if it is on a binary J build (HZA6 or HZC2).
2. Whether niri works on simpledrm with the Panfrost GPU. It has never been shown.
3. Whether DisplayPort video can work on a G998B. The wiring matches, mode negotiation exists, and no picture has been shown.
4. Stock restore. Neither omnipha nor unboundsrv has exercised it.
5. Whether the host-role boot fix works in the host-role case, and why the port once reported host role while cabled to a PC or charger.
6. Your board revision, DRAM size and reserved memory compared with omnipha's test unit (the device tree is fixed inside the kernel).
7. Which display hardware layer the p3s bootloader scans out from (needed for a native display driver).
8. How USB 3 and DisplayPort will share one PHY and one Type-C controller when the two projects' changes are merged, and whether the p3s bootloader restricts DisplayPort memory access.
9. Whether Arch Linux ARM and a patched Arch Mesa work on omnipha.
10. When exactly Knox trips (unlock or first custom image).
11. Heat and battery life: there is no suspend, and no CPU frequency scaling without unboundsrv's patch.
12. Whether the Wi-Fi firmware variant documented by omnipha matches your module. On omnipha's working unit it was the `c1` firmware with the `ES40_semco_c1` settings file, not the README's default `c0`.

## 6. Links we could not open

Open these by hand if you want the missing information.

| Link | What was wanted, and what happened |
|---|---|
| [Samsung open source search](https://opensource.samsung.com/uploadSearch?searchValue=SM-G998B) | Official kernel source names and versions; HTTP 403 |
| [Wayback copy of the same](http://web.archive.org/web/20250725122642/https://opensource.samsung.com/uploadSearch?searchValue=SM-G998B) | Same; loaded with no entries |
| [Samsung open source mobile list](https://opensource.samsung.com/uploadList?menuItem=mobile&classification1=mobile_phone) | Same; HTTP 403 |
| [Codeberg repo search](https://codeberg.org/explore/repos?q=exynos2100) | Other ports and repos for p3s or Exynos; HTTP 429 |
| [Codeberg search API](https://codeberg.org/api/v1/repos/search?q=p3s) | Same; HTTP 429 |
| [Codeberg "exynos" search](https://codeberg.org/explore/repos?q=exynos) | Same; HTTP 429 |
| [lore, samsung-soc list](https://lore.kernel.org/linux-samsung-soc/?q=exynos2100&x=A) | Posted Exynos 2100 kernel patches; HTTP 403 |
| [lore, all lists](https://lore.kernel.org/all/?q=exynos2100) | Same; HTTP 403 |
| [lore, by chip number](https://lore.kernel.org/all/?q=s5e9840&x=A) | Same; HTTP 403 |
| [sourcehut search](https://sr.ht/projects?search=exynos) | sourcehut projects; search filter had no effect |
| [GrapheneOS display modules](https://github.com/GrapheneOS/kernel_google-modules_display) | Pixel DisplayPort driver; HTTP 404. The name was a guess; a copy was found in tensynos |
| [tadiphone project search](https://dumps.tadiphone.dev/api/v4/projects?search=p3s) | Other dumps; HTTP 404 (the site's HTML pages were used instead) |
| [postmarketOS niri package (aarch64)](https://pkgs.postmarketos.org/package/master/postmarketos/aarch64/postmarketos-ui-niri) | Package dependencies; HTTP 500 |
| [pmaports code search](https://gitlab.postmarketos.org/api/v4/projects/postmarketOS%2Fpmaports/search?scope=blobs&search=niri) | niri package files; no usable output |
| [postmarketOS wiki search](https://wiki.postmarketos.org/wiki/Special:Search?search=SM-G998B) | Device page; no results extracted |
| [postmarketOS package search](https://pkgs.postmarketos.org/packages?name=*niri*) | niri package list; no results extracted |
| [Arch ARM wvkbd](https://archlinuxarm.org/packages/aarch64/wvkbd) | Version; 404, not packaged |
| [Arch ARM lisgd](https://archlinuxarm.org/packages/aarch64/lisgd) | Version; 404, not packaged |
| [Heimdall README](https://git.sr.ht/~grimler/Heimdall/blob/master/README.md) | S21 caveats; nothing relevant found |
| [SammyGuru on One UI 8](https://sammyguru.com/breaking-samsung-removes-bootloader-unlocking-with-one-ui-8/) | Whether the unlock removal survives a downgrade; HTTP 406. That claim stays unproven |
| XDA forums, including [One UI 7 firmware thread](https://xdaforums.com/t/oneui-7-ota-fw-for-galaxy-s21-series.4731330/) | Versions that run custom kernels; HTTP 403 |
| [GitHub API, t2s kernel base commit](https://api.github.com/repos/jimmycarles9991-glitch/t2s-mainline-linux/commits/e767a4ea70a3992c37ed604157d32f0dfbf9b1e3) | The pinned kernel base; HTTP 422, resolved through torvalds/linux instead |

Cited from search-result summaries only and not opened in the original research: XDA threads (including the odin4 thread linked in section 2.4), [SamMobile firmware number guide](https://sammobile.com/news/how-to-read-and-understand-samsung-firmware-numbers), [a NixOS pull request moving a PinePhone to niri](https://git.lyte.dev/lytedev/nix/pulls/933) and the Black Hat paper. The [SamMobile article on One UI 8](https://www.sammobile.com/news/say-goodbye-to-your-custom-roms-as-one-ui-8-kills-bootloader-unlock/) was opened by the verifier and does not mention downgrades.

## 7. Safety rules

**Partitions you never write by hand:**
- `efs`, `sec_efs`, `cpefs` (IMEI and radio data; loss can be unrecoverable).
- `bootloader` / `sboot` / BL, including the boot LUNs (`sdb` to `sde` in the t2s notes).
- The partition table (PIT). Never repartition.
- `param`, `up_param`, `radio` / `modem`.
- `vbmeta*`, keystorage, keyrefuge, and `optics` (names from the t2s notes).

The only writes this plan makes by hand are `boot` and the root filesystem on `userdata`. The optional Magisk step is the exception: it flashes a complete firmware set including the bootloader.

**Flashing rules:**
- Never flash any t2s image or release on p3s.
- Never flash a firmware binary lower than the phone's current one. Never relock the bootloader while anything is non-stock (general practice, unverified here).
- Use a fresh session with a single `heimdall flash --BOOT` command. Do not use `--resume`: on a G998B it once reported success while the old image seemed to remain. Always verify the flash. "Failed to receive reboot confirmation" is reported harmless.
- Check partition labels before any `dd`. Numbers such as `sda34` can differ; use the partition name.
- If you took the Magisk route, do not flash stock `boot` or `vbmeta` alone onto it.
- Do not guess hardware register writes, and do not copy t2s voltages, charger limits, panel commands or NFC radio settings to p3s.
- If S-Boot is destroyed, no public recovery tool was found for this chip. Recovery would need Samsung service.

**Restore path (not tested):** enter download mode (from off, hold Vol Up and Vol Down and plug into the computer; Vol Down and Power forces a restart), flash the saved stock `boot.img` with `heimdall flash --BOOT boot.img`, then factory reset from stock recovery. If that fails, flash the full stock package with a binary at least as new as the phone's. **Neither omnipha nor unboundsrv has exercised restoring to stock.** Knox stays tripped either way.
