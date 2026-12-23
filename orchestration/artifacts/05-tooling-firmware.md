# 05 - Tooling and reference for mainline Linux on SM-G998B (p3s, Exynos 2100)

Researched 2026-12-22, read-only. No firmware downloaded, no tool run against a phone.
"Pushed/stars" come from the GitHub API on that date. UNVERIFIED = not confirmed from a source.

## 0. Findings that change the plan

| Finding | Evidence |
|---|---|
| A p3s port already exists: postmarketOS/Nura, downstream 5.4 kernel. Console boot, USB net, Wi-Fi, panel work; no GPU; touch untested. 0 stars, pushed 2026-10-27, AI-assisted, not upstream. | https://github.com/andersabra/samsung-p3s-postmarket-port |
| p3s Wi-Fi is **BCM4389**, t2s uses BCM4375. t2s Wi-Fi work does not carry over as is. | port above; dump `vendor/firmware/wifi` (`nvram.txt_4389_*`); t2s `firmware/README.md` |
| Stock boot is **header v3 with vendor_boot v3**; DTB is in vendor_boot; DTBO separate (8 overlays, `SAMSUNG,P3S_EUR_OPENX`); boot and vendor_boot 64 MiB; boot has AVBv2 footer. | dump branch `...G998BXXSDGXI5...`, `boot/info.txt`, `vendor_boot/info.txt`, `dtbo/` |
| Unlock needs One UI 7 or older. Community reports say One UI 8 removed unlocking. Latest G998B OTA in Samsung metadata is Android 15, so no One UI 8 seen for it. | section 1 and 3 links |
| Arch Mesa 26.3.2 and Mesa main have **no Mali-G78 (PROD_ID 9,2,2)** entry, only G68 (9,2,4). Stock Arch falls back to llvmpipe. Patched Mesa needed. | https://gitlab.freedesktop.org/mesa/mesa/-/raw/mesa-26.3.2/src/panfrost/model/pan_model.c ; t2s `mesa/README.md` |
| hubble (Exynos USB unbrick) has no Exynos 2100 data (newest is 9830). If S-Boot is destroyed, no public recovery was found. | https://github.com/halal-beef/hubble (`ExynosData/`) |
| t2s README says `fastboot flash boot`, but its `tools/flash.sh` uses adb + su + dd. Stock Samsung download mode speaks the Odin/Loke protocol, not fastboot (general knowledge, UNVERIFIED here). Plan on dd or Odin-protocol tools. | https://github.com/jimmycarles9991-glitch/t2s-mainline-linux |

## 1. Stock firmware from Linux

| Tool / URL | What | Maintained? | Note |
|---|---|---|---|
| https://github.com/topjohnwu/samloader-rs | FUS download + Odin-protocol flash, CLI/web/Android; AUR `samloader-rs-bin` 3.0.0 | Yes: pushed 2026-12-18, release 3.0.0 (2026-12-16), 527 stars | **Recommended.** Magisk docs use it |
| https://github.com/zacharee/Bifrost | GUI downloader; AUR `bifrost-bin` 2.1.4 | Yes: pushed 2026-12-02, release 2.1.4 (2026-08-24), 1715 stars | README says there is a method not needing an IMEI; open issues are mostly TAC/IMEI requests |
| https://github.com/ivanmeler/SamFirm_Reborn | .NET GUI/CLI | Pushed 2026-08-22, 298 stars | Windows-oriented; no licence (issue 18) |
| https://github.com/Azkali/samloader | Python samloader fork for the new "Smart" FUS protocol | 2026-06-30, 0 stars | Issue 1: needs `DEVICE_IMEI_PUSH` in BinaryInform or returns S01 |
| https://github.com/samloader/samloader | Original Python | **Archived**; fork above says it stopped working | Do not use. AUR `samloader-git` is an old fork |
| https://github.com/jesec/samfirm.js | TS downloader | Stale (2023-12); issues 4-7 report 403 | Do not use |
| DNNABI/SamFirmware-Orchestrator, fiendmotormanamplify/Samfirm-Full-Setup, samfirm-reborn/.github, bifrost-csc/.github | Look like lure/impersonation repos (judgement from names/descriptions, contents not audited) | - | **Do not download** |

Do not put an IMEI into any third-party web service. If a tool needs one, it goes only to Samsung's FUS.

### Version string, CSC and binary number

- Metadata (no image): `https://fota-cloud-dn.ospserver.net/firmware/<CSC>/SM-G998B/version.xml` (answered with a `Kies2.0_FUS` user agent; 403 with plain curl).
- Latest seen for BTU, XEF, DBT, PHN, XEO, ITV, XSA, TUR, KSA, AUT, TPA, ZTO, XSG: `G998BXXSJHZC2` (`o="15"` = Android 15); CSC part `G998BOXMJHZC2` (ZTO: `OWO`). EUX, EUY, INS returned an empty `latest`.
- Read the string after `G998B`: region (`XX`), `U`/`S`, **bootloader binary = 5th character from the end**, then Android letter, year, month, build. `...XXS J HZC2` = binary J. Digits 1-9 then letters. The layout matches SamMobile's guide (https://sammobile.com/news/how-to-read-and-understand-samsung-firmware-numbers) and the version.xml history (U4, U5, S6, ...); the letter-to-number mapping (J = 19) is inference.
- Third-party trackers disagree on the newest build (SamDB lists `...XXUJHZF2`, https://samdb.org/model/SM-G998B); the version.xml above is Samsung's own metadata.
- Rule: never flash a binary lower than the phone's (fused anti-rollback; flash fails with SW REV check). Take the CSC the phone already has (Settings > About > Software info, or `adb shell getprop ro.csc.sales_code`) and a build equal to or newer than `ro.boot.bootloader`. A newer build can raise the binary permanently.
- Keep a full 4/5-file package (BL, AP, CP, CSC, HOME_CSC) of the exact installed build **before** unlocking.

## 2. Flashing from Linux

| Tool / URL | What | Maintained? | Note |
|---|---|---|---|
| https://github.com/topjohnwu/samloader-rs | Flash BL/AP/CP/CSC, raw images, vbmeta flag patch, PIT dump/print | Yes | Derived from grimler's Heimdall. Open issues 55 (session not ended after failed flash, next handshake fails), 59 (super pre-flight fails for ordinary CSC) |
| https://git.sr.ht/~grimler/Heimdall | The maintained Heimdall; Arch `extra/heimdall` 2.2.2 | Yes (commits about 3 months ago) | Partition-level flashing (`--BOOT boot.img`). One web search found no success or failure report for S21/Exynos 2100; tracker not read: UNVERIFIED on G998B |
| https://github.com/Benjamin-Dobell/Heimdall | Original | Last push 2024-08 | Superseded |
| https://github.com/JingMatrix/Heimdall | Fork, v2.2.3 (2025-12) | Some | Alternative |
| https://github.com/Llucs/odin4 | **Open-source reimplementation** (C++), `--check-only` dry run | Yes: pushed 2026-12-19, v7.3.1, 121 stars | Not Samsung's odin4. Open issue 299 (protocol fixes) |
| AUR `odin4-cli` 1.2.1 | **Leaked Samsung binary** (https://forum.xda-developers.com/t/official-samsung-odin-v4-1-2-1-dc05e3ea-for-linux.4453423/) | Frozen | Closed source; unofficial distribution |
| https://github.com/Samsung-Loki/Thor | C# flash utility, Linux only, needs .NET 7 runtime; AUR `thor-flash-utility` 1.1.0 | **Archived**, last push 2025-06, 417 stars | README lists NAND erase / EFS clear options: avoid. `LegacyThor`, `Syndical` archived |
| https://github.com/EsaiJJ/Freyja | Flasher based on Heimdall + odin4 ("Freya"?) | 0 stars | Unclear it is the "Freya" meant: UNVERIFIED |
| https://github.com/rebeeh/exynos-loke-rescue | Loke protocol driver | Archived, 0 stars | Low trust |
| https://github.com/Samsung-Loki/samsung-docs | Odin protocol, PIT, FUS docs (`docs/Odin/*.md`) | Archived | Best protocol notes found |

Download-mode entry: a single blog post says newer security updates replace the usual key combo with a blue "D2" screen, bypassed by holding both volume keys; the author also turned off Auto Blocker / screen lock (https://dev.to/am19x/how-samsungs-2026-security-update-broke-download-mode-and-how-to-fix-it-3iof). UNVERIFIED; test download-mode entry before unlocking.

Recovery if boot is bad:
1. Download mode (S21: phone off, hold Vol Up + Vol Down and plug USB to a PC; forced restart Vol Down + Power. Key combos from general knowledge, UNVERIFIED).
2. Reflash the `boot` image dumped from this phone (safe-order step 8, the one that last booted; with Magisk, the patched one), plus `vendor_boot`/`dtbo` from your dumps if touched. Do not flash stock `boot`/`vbmeta` alone from the AP tar onto a Magisk install (Magisk brick warning).
3. Else flash the full stock package (BL, AP, CP, CSC), binary >= current.
4. If download mode is gone (S-Boot damaged): Samsung service or board-level UFS tools. Never write `sboot`/BL, `pit`, `efs`, `modem` by hand.

## 3. Unlock and root

| Item | Detail | Source |
|---|---|---|
| Unlock | Developer options > OEM unlocking; download mode; long-press Vol Up; **wipes data**; finish setup online and check the toggle is greyed out | https://topjohnwu.github.io/Magisk/install.html |
| Knox | Installing Magisk trips the warranty bit permanently (Samsung Pay, Secure Folder etc. affected; the feature list is general knowledge) | same |
| KnoxGuard / KG | Download mode shows it. `Active`/`Locked` blocks; `Prenormal` should clear after 168 h uptime | same |
| VaultKeeper | Not mentioned on the Magisk page; no authoritative source found. UNVERIFIED | - |
| One UI 8 | Removes unlocking; reported irreversible by downgrade. Do not take any OTA | https://www.sammobile.com/news/say-goodbye-to-your-custom-roms-as-one-ui-8-kills-bootloader-unlock/ ; https://sammyguru.com/breaking-samsung-removes-bootloader-unlocking-with-one-ui-8/ |
| Magisk flow | Patch the **AP tar** in the Magisk app, `adb pull` it (not MTP), flash patched AP + BL + CP + CSC (wipe). Upgrades: patch new AP, use HOME_CSC. OTAs stop working. Do not restore stock boot/recovery/vbmeta alone on a Magisk install (brick warning) | Magisk docs |
| KernelSU | Docs say KNOX Samsung devices cannot use LKM mode and no ready images are published; on 5.4 non-GKI you must build your own. Magisk is the simpler route to get root for `dd` | https://kernelsu.org/guide/installation.html |
| vbmeta | Stock images carry AVBv2 footers. LineageOS tree builds vbmeta with `--flags 3`, TWRP tree with `--flag 2`. samloader-rs can patch vbmeta flags. Magisk docs have no Samsung vbmeta step (patched AP handles it) | https://github.com/Exynos2100-common/android_device_samsung_universal2100-common ; https://github.com/Exy2100-LOS/twrp_device_samsung_p3s |
| SEANDROIDENFORCE / AVB footer | Trees append `SEANDROIDENFORCE` to built images; t2s `bootloader/pack.py` carries the stock tail and AVB footer over (hash then stale) and relies on the unlocked bootloader. Keep the tail; whether S-Boot rejects an image without it: UNVERIFIED (expect only a warning) | TWRP `bootimg.mk`; t2s `pack.py` |
| Versions known to run custom kernels on p3s | Proton+ (5.4, Exynos 2100) lists S21 Ultra p3s; its releases mention One UI 8.5 / Android 16 compatibility (custom ROMs, not official S21 firmware) and import changes from G996BXXSHHYJ1. The pmOS port uses commit a0d73239 on a phone with December 2024 security patch; its One UI version and bootloader build are UNVERIFIED. No list of exact stock builds found | https://github.com/ProtonKernel/Proton/releases ; andersabra repos; https://xdaforums.com/t/oneui-7-ota-fw-for-galaxy-s21-series.4731330/ (search snippet only) |

Relocking the bootloader while any partition is non-stock risks a brick: general practice, UNVERIFIED here. Samsung "Auto Blocker" may block download-mode USB flashing: UNVERIFIED, turn it off first.

## 4. Unpacking and inspection

| Tool | What | Maintained? | Note |
|---|---|---|---|
| Arch `extra/android-tools` 37.0.1 | adb, fastboot, `mkbootimg`, `unpack_bootimg`, `repack_bootimg`, `mkdtboimg`, `avbtool`, `lpunpack`, `lpdump`, `simg2img` (checked with `pacman -Ql` on the host) | Yes | Covers most of this section |
| https://github.com/topjohnwu/Magisk (`magiskboot`; AUR `magiskboot-bin` 31.1) | unpack/repack boot and vendor_boot | Yes, 2026-12-17 | |
| https://github.com/cfig/Android_boot_image_editor | boot/vendor_boot/vbmeta/dtbo unpack-repack | Yes, 2026-12-21, 1337 stars | |
| https://github.com/LineageOS/android_system_libufdt (`utils/src/mkdtboimg.py`) | dump/create dtbo.img | Mirror, 2026-10 | Already in `android-tools` as `mkdtboimg` |
| `dtc` (Arch `dtc`) | `dtc -I dtb -O dts` | Yes | `/sys/firmware/fdt` on the rooted phone gives the merged live tree (best reference) |
| https://github.com/PabloCastellano/extract-dtb | split appended DTBs | 2023-01 | Not needed for v3 vendor_boot |
| https://github.com/unix3dgforce/lpunpack ; https://github.com/LonelyFool/lpunpack_and_lpmake | split super.img | 2025-03 / 2023-07 | |
| https://github.com/erofs/erofs-utils | EROFS | Yes | LineageOS tree builds vendor as ext4; stock fs type UNVERIFIED |
| https://github.com/sebaubuntu-python/dumpyara ; https://github.com/AndroidDumps/dumpyara | dump a firmware package to a tree | 2026-11 / 2025-07 | |
| https://github.com/osm0sis/Android-Image-Kitchen | boot unpack | 2023-04 | Older |

### Public dumps and trees

- Dump: https://dumps.tadiphone.dev/dumps/samsung/p3s (clone `https://dumps.tadiphone.dev/dumps/samsung/p3s.git`). Now served by cgit, not GitLab. Branches: XXU3ZUID, XXU3BUKG (A12), XXU8EWF1 (A13), XXSBGXED, XXSDGXI5 (A14), and `p3sksx` G998NKSS6GXGJ (Korea). **No One UI 7 dump.** Latest tree has boot/, vendor_boot/ (dtb, dts), dtbo/ (dts), kallsyms.txt, aosp-device-tree, vendor/firmware.
  - https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-12-SP1A.210812.003-G998BXXU3ZUID-release-keys
  - https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-12-SP1A.210812.016-G998BXXU3BUKG-release-keys
  - https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-13-TP1A.220624.014-G998BXXU8EWF1-release-keys
  - https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-14-UP1A.231005.007-G998BXXSBGXED-release-keys
  - https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sxxx-user-14-UP1A.231005.007-G998BXXSDGXI5-release-keys
  - https://dumps.tadiphone.dev/dumps/samsung/p3s/tree/?h=p3sksx-user-14-UP1A.231005.007-G998NKSS6GXGJ-release-keys
- p3s firmware blobs: https://github.com/andersabra/firmware-samsung-p3s (third-party copy of proprietary files; prefer your own phone).
- Device trees: https://github.com/Exynos2100-common/android_device_samsung_p3s , `..._universal2100-common`, `android_kernel_samsung_universal2100` (2024-09); https://github.com/sino-Git379/android_device_samsung_p3s (pushed 2026-12-06); https://github.com/Exy2100-LOS/twrp_device_samsung_p3s ; https://github.com/afaneh92/android_device_samsung_p3s .
- TWRP tree says header v2: that is its recovery image; boot is v3 (LineageOS common tree sets boot 3, recovery 2; dump confirms boot 3).

### Porting notes for t2s -> p3s boot image

- `pack.py` handles v0-v4 and, in mainline mode, places the DTB inside the kernel section, so only `boot` is written. The stock `vendor_boot` (ramdisk, cmdline, DTB) and `dtbo` stay and are still processed by S-Boot; how it patches the handed-over tree was not studied here.
- `pack.py` checks for the arm64 Image magic on whatever kernel it wraps; in mainline mode (`--image`) that is the supplied mainline Image, which must be uncompressed.
- t2s docs: Android <-> Linux switching is done by rewriting `boot` from the phone; a non-booting image leaves only download mode plus the PC (`docs/S21_Exynos2100.md` around the boot-swap section). Its docs showed no evidence for how `fastboot flash boot` would work on stock S-Boot.

## 5. S-Boot / Exynos low level

| Reference | What | Risk |
|---|---|---|
| https://i.blackhat.com/BH-US-24/Presentations/BH-USA-24-Rossi-AttackingSamsung.pdf | Attack research on Samsung Galaxy boot chain | Read-only |
| https://github.com/halal-beef/hubble (pushed 2026-12-19) | USBDL unbrick from a BL tar, up to Exynos 9830 | Not for 2100 |
| https://github.com/halal-beef/exynos-usbdl-docs ; `sboot-split-detector` | USBDL protocol notes; sboot split finder | Read-only / analysis |
| https://github.com/frederic/exynos-usbdl | BootROM exploit for 8890/8895 only; write-up https://fredericb.info/2020/06/exynos-usbdl-unsigned-code-loader-for-exynos-bootrom.html | Not applicable; risky |
| https://github.com/bkerler/sboot_dump (99 stars, 2026-04) ; https://github.com/nitayart/sboot_dump | RAM dump over sboot upload mode | Reads only, but needs debug level raised; applicability to 2100 UNVERIFIED |
| PIT: `samloader print-pit`/`dump-pit`, https://github.com/oznotes/Pit , samsung-docs `docs/PIT.md` | PIT parsing | Dump/print safe; **repartition / PIT flash is high risk** |
| ECT / ACPM blob parsers | Search inconclusive (GitHub and one web search). The t2s ACPM drivers in `kernel/drivers/` are the practical reference | - |
| https://sstic.org/media/SSTIC2024/SSTIC-actes/when_vendor1_meets_vendor2_the_story_of_a_small_bu/SSTIC2024-Article-when_vendor1_meets_vendor2_the_story_of_a_small_bug_chain-rossi-bellom_neveu.pdf ; https://blog.quarkslab.com/reverse-engineering-samsung-s6-sboot-part-i.html | Boot chain research on other Samsung SoCs; nothing found specific to Exynos 2100 | Read-only |

## 6. Userspace: Arch Linux ARM + niri

### Availability

| Package | Arch Linux ARM aarch64 | Note |
|---|---|---|
| niri | 26.04-2 (upstream latest tag v26.04) | https://archlinuxarm.org/packages/aarch64/niri . Repo moved to https://github.com/niri-wm/niri (29.7k stars, pushed 2026-12-21) |
| mesa | 26.3.2 | No G78: build with the t2s patch (https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/tree/HEAD/mesa, written against 26.2.4, may need re-anchoring) |
| waybar 0.16.0, fuzzel 1.15.1, mako 1.11.0, swaylock 1.8.6, swayidle 1.9.1, swaybg 1.2.2, greetd 0.10.3, greetd-regreet 0.5.0, greetd-gtkgreet 0.8, cage 0.3.1, squeekboard 1.43.1, xwayland-satellite 0.8.3, wlr-randr 0.5.0 | yes | https://archlinuxarm.org/packages/aarch64/NAME |
| wvkbd (AUR 0.21), lisgd (AUR 0.4.0) | not in ALARM repos (404) | build from AUR |

Also packaged in Alpine edge aarch64 (26.04-r1) and as postmarketOS `postmarketos-ui-niri`.

### Build and GPU requirements

- From source: Rust >= 1.88, smithay from git with `renderer_gl` (`Cargo.toml`). Build deps in wiki Getting-Started (libudev, libgbm, libxkbcommon, EGL, wayland, libinput, dbus, libseat, pipewire, pango, libdisplay-info).
- Needs working EGL/GLES + DRM/KMS + GBM. No software renderer in release (PR 3959 and issue 218 open); running on llvmpipe should be treated as unsupported/unreliable. Exact GLES minimum: UNVERIFIED (smithay GlesRenderer, GLES 2+ from memory).
- The t2s display is not a real DECON driver: it is a custom `exynos2100_scanout`/simpledrm KMS device scanning the bootloader-set framebuffer, with rendering on Panfrost (kmsro). t2s reports GNOME works this way; **niri on it is untested**. p3s would need the scanout path adapted to 1440x3200.

### Split render/display (kmsro)

- Wiki: "Asahi, ARM, and other kmsro devices": niri may fail to pick the render device (black screen). Set `debug { render-drm-device "/dev/dri/renderD128" }`, else try each card node. https://github.com/niri-wm/niri/blob/main/docs/wiki/Getting-Started.md
- https://github.com/niri-wm/niri/issues/320 (open): PinePhone Pro does not start out of the box; same workaround (reported to still be needed 2025-12 on Pinebook Pro). Related: #151 (closed), #1084 Pinebook Pro corruption (closed).
- t2s reports GNOME holding `card2`, so expect several DRM nodes; `debug { ignore-drm-device ... }` (since 25.11) can hide unwanted ones (wiki Configuration: Debug Options).
- Card numbering can change between boots with two devices; verify on the device (inference).

### Config starting point (untested)

```kdl
output "Unknown-1" {   // take the real name from: niri msg outputs
    scale 3.0          // ~480x1067 logical; 3.5 gives ~411x914 (my suggestion)
    transform "normal" // panel is portrait; "90"/"270" for landscape (counter-clockwise)
}
input {
    touch  { map-to-output "Unknown-1"; }
    tablet { map-to-output "Unknown-1"; }
}
```
- Scale may be fractional, 0-10; niri guesses if unset. https://github.com/niri-wm/niri/blob/main/docs/wiki/Configuration%3A-Outputs.md
- `calibration-matrix`: tablet since 25.02, touch since 25.11. Wiki Configuration: Input.

### Touch and stylus

- Release touch support: tap/click input, Mod+drag window move, second-finger tap toggles floating (25.11), DnD edge scroll/workspace switch. **No general touchscreen swipe gestures**: PRs https://github.com/niri-wm/niri/pull/3180 and /3771 are open. `lisgd` can fill the gap (runs `niri msg action ...`; combination untested).
- Tablet/stylus: tablet input, `map-to-output`, `map-to-focused-output` (26.04); stylus button binds merged (PR 3745, 2026-06), pen window drag "next release". Per-device config is open PR 1856. S Pen on p3s also needs a kernel digitizer driver (Wacom-type, not covered by t2s, which has no S Pen): UNVERIFIED.
- Output transform with touch: PR 4935 concerns only the nested winit backend.

### Phone shell pieces (suggestion; combination untested)

| Role | Pick | Note |
|---|---|---|
| On-screen keyboard | squeekboard (packaged; auto show/hide via input-method) or wvkbd (https://github.com/jjsullivan5196/wvkbd, pushed 2026-12-11; manual toggle) | Open: #3971 OSK focus change on multi-monitor; PR 3984 virtual-keyboard focus |
| Bar | waybar with large buttons (OSK toggle, close, workspace) | |
| Launcher | fuzzel; `nwg-drawer` for a touch grid (availability UNVERIFIED) | |
| Lock | swaylock | No on-screen input of its own. niri shows input-method layers on the lock screen, but whether an OSK appears with swaylock is UNVERIFIED (issue 4899 was closed as LLM-written). **Test with SSH available before relying on it** |
| Greeter | greetd + regreet inside cage; start with autologin | OSK in greeter UNVERIFIED |
| Also | portals gtk + gnome, a polkit agent, xwayland-satellite | wiki Important-Software |

### niri on phones / SBCs

- postmarketOS ships `postmarketos-ui-niri` (https://pkgs.postmarketos.org/package/master/postmarketos/x86_64/postmarketos-ui-niri, search snippet: requires hardware acceleration).
- https://git.lyte.dev/lytedev/nix/pulls/933: PinePhone session moved to niri (WIP, closed; snippet only).
- PinePhone Pro and Pinebook Pro reports: issues 320, 1084. No report found of niri on an Exynos phone.

## Safe order of operations before first flash

| # | Step | Risk |
|---|---|---|
| 1 | Turn off auto-updates; do not accept any OTA. Record model, CSC, `ro.boot.bootloader`, Android/One UI version | None. An accidental One UI 8 update or binary bump is irreversible |
| 2 | Check eligibility: model is exactly SM-G998B, One UI <= 7, OEM unlocking toggle present, KG not Active/Locked | None |
| 3 | Back up personal data off the phone | None; step 6 wipes |
| 4 | Download the matching full stock package (binary >= current), verify, keep on the Arch host | None |
| 5 | Test the flashing tool read-only: enter download mode, `samloader detect` / `print-pit` / `dump-pit` (or odin4 `--check-only`), reboot | Low; a hung session needs a forced reboot |
| 6 | Unlock bootloader | **Data wipe**; Play Integrity affected |
| 7 | Patch AP with Magisk, flash AP+BL+CP+CSC | **Knox fuse trips permanently**; wrong package or binary gives a failed flash/soft brick |
| 8 | With root: dump `boot`, `vendor_boot`, `dtbo`, `vbmeta*`, `recovery`, `efs`, `sec_efs`, PIT, and `/sys/firmware/fdt`; checksum; store two copies, never publish | Reading is safe; losing EFS loses IMEI/radio |
| 9 | Copy firmware blobs from `/vendor/firmware` | None |
| 10 | Rehearse recovery: reflash stock `boot` from the PC in download mode and confirm it boots (with Magisk, use the patched one) | Low; do not skip |
| 11 | Build the image; check header v3, size <= 64 MiB, stock tail kept | None |
| 12 | Flash **only `boot`** (dd with sha256 check). Note: the first non-Android boot has no adb, so recovery is download mode from buttons | Boot loop possible, recoverable while S-Boot and download mode are intact. Battery drain or a hung kernel: force restart, charge first |
| 13 | Any rootfs written to `userdata` | Erases Android data |

## Could not access

| URL | Hoped to get | Outcome |
|---|---|---|
| `https://fota-cloud-dn.ospserver.net/firmware/EUX/SM-G998B/version.xml` (plain curl, http and https) | latest build | 403/empty; succeeded with an updater user agent |
| `https://dumps.tadiphone.dev/api/v4/projects?search=p3s` (and `/api/v4/projects/dumps%2Fsamsung%2Fp3s`, `/-/refs`) | project search | 404 (cgit); used the HTML pages |
| `https://pkgs.postmarketos.org/package/master/postmarketos/aarch64/postmarketos-ui-niri` | package dependencies | HTTP 500 |
| `https://gitlab.postmarketos.org/api/v4/projects/postmarketOS%2Fpmaports/search?scope=blobs&search=niri` | niri package files | no usable output |
| `https://archlinuxarm.org/packages/aarch64/wvkbd`, `.../lisgd` | versions | 404 (not packaged) |
| `https://github.com/Rosentti/android_device_samsung_p3s` | BoardConfig | empty repository |
| `https://wiki.postmarketos.org/wiki/Special:Search?search=SM-G998B` | pmOS device page | no results extracted |
| `https://pkgs.postmarketos.org/packages?name=*niri*` | niri package list | no results extracted |
| `https://git.sr.ht/~grimler/Heimdall/blob/master/README.md` | S21 caveats | no matching text |

Not opened (cited from search-result summaries only, not fetch failures): XDA threads, SamMobile/SammyGuru articles, git.lyte.dev PR, Black Hat PDF.
