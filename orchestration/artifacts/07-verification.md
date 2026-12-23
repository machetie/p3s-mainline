# 07 - Independent verification of notes 01-06

Date: 2026-12-22. Read-only: `gh api`, issue threads, raw file fetches, HTTP checks. Nothing cloned, built, flashed or run from any repo.
A = omnipha/linux-samsung-s21-exynos2100, B = jimmycarles9991-glitch/t2s-mainline-linux, U = papadopouloskyriakos/unboundsrv.
CONFIRMED = read in a primary source. UNPROVEN = no source establishes it. "Source only" = not observed on hardware.

## Findings, most severe first

1. **Unlock is shown on HYK1 (binary I) only; none is recorded on the newer HZA6 or HZC2 builds (binary J).**
   U's unlock path was done on `G998BXXSIHYK1` (U howto:55). Samsung's version.xml (BTU) lists latest `G998BXXSJHZC2` (o="15"), with HZA6 and HYK1 earlier. A phone updated to a J build cannot go back. Note 06 section 6 says "Samsung's last patch ... was January 2026"; U howto:42-43 says the last **regular** patch, with updates ended in February 2026. Note 06 dropped "regular". A later build does not by itself contradict U (the build-code month is a convention, not a patch level). Indirect hint only: A `p3s-rescue/firmware/README.md:29` takes mb011's stock vendor.img from `...XXSJHZC2`. Check the OEM unlocking toggle on the owner's phone first.
2. **No commit of A is both fixed and verified in the failing case** (claim a). Note 06 step 2 proposes "main + the init hunk of b35408fd2"; that exact combination has never been built or booted. b35408fd2 itself has been (device mode only).
3. **niri on simpledrm + Panfrost is UNPROVEN** (claim c). Note 06's heading "expected to work with a patched Mesa" rests on a source trace. B saw `gbm_create_device failed` on simpledrm. Keep the GBM gate in the plan.
4. **Note 06 is stale on DP wiring** (lines 91, 172: "check / unknown whether p3s DP GPIOs match t2s"). They match, on all 8 p3s revisions (claim f). Note 03 is right.
5. **Note 05 safe-order step 7 adds a Magisk full AP+BL+CP+CSC flash** that the mainline A path does not need (A and U write only `boot`). It writes the bootloader for the sake of root, used in step 8 for EFS and partition dumps. Treat as optional and decide deliberately. Note 05 also dates the Knox trip to step 7; U howto:30 says the Knox bit trips for good as part of this process and note 06 places it at unlock. When it trips (unlock or first custom image) is UNPROVEN here.
6. **Small factual errors.**
   - Note 03 section 4: GrapheneOS-Archive bcmdhd_bcm4389 "last push 2026-08-29". API `pushed_at` is 2025-09-03; 2026-08-29 is `updated_at`.
   - Note 01 line 47 lists `Rosentti/android_device_samsung_p3s` as a device tree; the repo is empty (note 05 says so).
   - A's STATUS.md says touch `s6sy761`; the chip is S6SY792 (claim g). Stale doc upstream, not a note error.

## Link liveness

Extracted 199 URLs and the `owner/repo` names. **0 dead repos or links among those cited as existing.**
- All GitHub repos checked resolve, including the 8 maxxponyata-sys split repos; GitHub blob/tree/PR deep links returned 200.
- Renamed (redirects work): `derekross/linux-omarchy-mobile` -> `omamobile/linux-omamobile`; `derekross/omarchy-mobile` -> `omamobile/omamobile`; `YaLTeR/niri` -> `niri-wm/niri` (noted in notes); gitlab/pkgs/wiki postmarketos.org -> nura.eco.
- Non-200 and already declared in the notes, or bot blocking: codeberg 429, sr.ht 418, xdaforums 403, fota version.xml 403 without the updater user agent (200 with it), pkgs.nura 500, archlinuxarm wvkbd 404 (reported as not packaged), tadiphone api 404, B commit e767a4ea 422. `.../aarch64/NAME` and `<CSC>` are templates.
- Description mismatches: the empty Rosentti device repo (listed in 01) is the only one found; the Rosentti vendor repo, also listed, is size 0.

## Claims

### a. UFS/USB/Wi-Fi lost when host role at boot: CONFIRMED in source; runtime seen only on an unmerged build
- `p3s-rescue/initramfs/init:489` gates `load_ufs_modules` on `GADGET_STATUS=0` at main `c3f0fc2bf`, `4e96a5b7b` (v103) and `352f6637c`; `p3s_rescue_defconfig` has `CONFIG_SCSI_UFS_EXYNOS=m`.
- Issue #255 (open): the only logged host-role failure (pmsg-ramoops) was on `a55e3d532`, which is **not on main**: compare `a55e3d532...main` gives main 0 ahead, 5 behind, so it is an unmerged build 5 commits beyond main. For main and v103 the claim is therefore **source only**. Wi-Fi loss follows because the rootfs never mounts.
- `b35408fd2` removes the gate; compare API: 21 commits ahead of main, on `feat/cp-ipc-252` only (41 ahead), no open PR.
- **Safest known-bootable** (rule: most recorded on-device boots with A's own init): v103 `4e96a5b7b`, on main (STATUS.md: warm boots and a cold boot; A's rollback image). It lacks the fix, so boot it with the port in device role (no dock). `b35408fd2` has the fix but only one recorded boot (2026-12-20 12:43Z, `dfp=0`, host-role path untested) and sits 21 unmerged commits ahead of main. In device role both boot.

### b. simpledrm 1440x3200@60, no native DECON/DSIM; keel is a phoc/wlroots fork: CONFIRMED
STATUS.md Display row (#205); DTS `exynos2100-p3s.dts:28-42`; `omnipha/keel` `DOWNSTREAM.md` (phoc v0.59.0) and `meson.build:72` (`wlroots-0.20 >= 0.20.2`).

### c. niri on display-only simpledrm + Panfrost: UNPROVEN; the option: CONFIRMED
- `render_drm_device` in `niri-config/src/debug.rs:15`; wiki Getting-Started "Asahi, ARM, and other kmsro devices" shows `render-drm-device "/dev/dri/renderD128"`; `tty.rs` `primary_node_from_config`.
- `tty.rs` (main `e94de141`): render-node falls back to the card node (supports note 06's warning not to point it at simpledrm); software EGL rejected; `render_node` from EGL must equal primary.
- niri #320 (open): samueldr ran niri on a Pinebook Pro with `render-drm-device "/dev/dri/card1"` (GPU card; display is card0). Real rockchip KMS, not simpledrm. Issue title says PinePhone Pro.
- Mesa 26.3.3 `pipe_loader_drm.c:181-183, 404-418` has the kmsro fallback to platform render nodes.
- niri #4647 concerns simpledrm removal. No report found of niri rendering on simpledrm + a separate GPU.

### d. No G78 in upstream Mesa or mainline Panfrost; A and B patch both: CONFIRMED
- Mesa `mesa-26.3.3` (latest tag) `pan_model.c`: Valhall 9.0.1, 9.0.3, 9.2.4 only. No 9.2.2.
- torvalds master `panfrost_gpu.c`: g57, g68, no g78 (0x9002).
- A: `drivers/gpu/drm/panfrost/panfrost_gpu.c:255-258`; `p3s-rescue/mesa/mesa-25.0.7-panfrost-add-Mali-G78.patch`.
- B: `kernel/patches/0100-t2s-intree.patch:3983-3989` (plus panfrost_device/drv/features/issues hunks); `mesa/patch_mesa_g78.py`.
- 0x9202 (hardware ID) and 0x9002 (masked kernel ID) are the same GPU; not a conflict.

### e. Both panels use DSC; DSC does not block B's approach: CONFIRMED for both using DSC; portability to p3s UNPROVEN
- Stock r22: s6e3had `dsc_en=1`, 2 encoders, slice height 40 (p3s:9097-9109); s6e3fab `dsc_en=1`, slices 540x120 (t2s:4213-4216, 4512-4513).
- B `exynos2100_scanout.c`: only writes `DMA_BASEADDR_Y8`/`DMA_SRC_SIZE` for flips; re-sends DSC_PRA and a hard-coded 1080x2400 PPS on re-enable. DSC handled downstream of the framebuffer (inference, consistent with code).
- Caps confirmed: `W 1080`, `H 2400`; boot fb `<= 16 MiB` (1440x3200x4 = 18.4 MB exceeds it); `max_width 1920`, `max_height H` (rejects 3200).
- Note 03's "cannot be assumed to fit" and note 06's "DSC is not the obstacle" are compatible: nobody has run it on p3s.

### f. DP wiring same as t2s: CONFIRMED at DT level. U has DP alt-mode patches: CONFIRMED (entry only). DP video on G998B: none found
- `dp,aux_sw_oe gpp13-3`, `sbu_sw_sel gpp12-0`, `usb_con_sel gpm17-0`, `dex_fhd_support`: identical in t2s r22 and p3s r02, r16-r22.
- MAX77705 node: same `fw_product_id 0x03`, IRQ gpa1-6, same `muic` support list start. No PTN36502/PS5169/redriver string in any p3s overlay. DP controller/PHY come from the shared SoC dtsi (per notes; dtsi not re-read).
- U `patches/0001-p3s-usb3-superspeed-and-dp-altmode-entry.patch` touches usbdrd PHY and `max77705_typec.c` (Discover Identity/Modes, Enter, Configure). No DP controller, PHY lane or scanout code.
- U howto:581-582: the alt-mode entry "was not retested end to end".
- The USB/PHY/dwc3 lines of the t2s and p3s r22 overlays diff identical (44 lines each).
- andersabra's postmarketOS port: code search for DisplayPort and DeX found nothing.
- U README:49 and howto:31: "no video output". No issue or repo found showing a picture on a G998B (searched A and U issues and one repo search; not exhaustive).

### g. BCM4389, S6SY792, W9020: CONFIRMED
- `p3s.config`: `CONFIG_BCM4389=m`, `CONFIG_EPEN_WACOM_W9020=m`; STATUS.md Wi-Fi row.
- Touch chip is **S6SY792**: A DTS:524 `"slsi,slsi_ts", "samsung,s6sy792"`; `s6sy761.c:860,1004` handles it with 16-byte events; stock r22:1562 `y792_p3.bin`. "S6SY761" is the mainline driver's name (and A's STATUS.md wording).
- Stock DTS r22:1861-1881 `wacom,w90xx`, `w9020_p3_c*.bin`. No mainline driver wired.

### h. Header v3 + separate vendor_boot; only `boot` written; rootfs on userdata: CONFIRMED
- tadiphone XXSDGXI5 `boot/info.txt` (header 3) and `vendor_boot/info.txt` (AOSP_VNDR, header 3, dtb offset); A `package-bootimg.sh` (v3, DTB built in), `flash-boot.sh` refuses vendor_boot/userdata; `usr/sbin/p3s-flash-rootfs` writes only PARTNAME=userdata.
- Implication: Android's system partitions and vendor_boot/dtbo stay on flash, but Android **cannot boot while `boot` holds Linux**, and A's path **destroys userdata** (apps and data). Returning = flash stock boot + factory reset (U: "Not exercised"). Not dual boot.
- Keeping Android data with a loop-file rootfs is B's t2s design (`docs/PARTITIONS.md`); on p3s it is UNPROVEN.

### i. Unlock on final firmware: One UI 8 removal CONFIRMED by press/U; unlock on the latest S21 build UNPROVEN
- Latest BTU build is `o="15"` (Android 15), so no One UI 8 in Samsung metadata for G998B (BTU checked only).
- See finding 1 for the binary I/J gap.
- "Irreversible by downgrade" (note 05) rests on search snippets the note says it did not open. A grep of the SamMobile page (200) for downgrade/irreversible/rollback found nothing; SammyGuru answered 406 (not checked). Note words it "reported"; treat as UNPROVEN.
- Heimdall **has** been used on a G998B (#255): a `--resume` flash reported "BOOT upload successful" and may not have landed (issue says unverified; later readback showed the old image); a fresh session with a single `heimdall flash --BOOT` worked. This supersedes note 05's "UNVERIFIED on G998B". Note 06's "harmless" covers only the reboot-confirmation message. Always verify the flash.
- KG "Prenormal ... 168h" and the Knox trip on Magisk install: CONFIRMED on the Magisk page.
- Key combo Vol Up+Vol Down + plug USB, long-press Vol Up: supported by U howto:125-134 (note 05 marked it unverified).
- OEM toggle may need up to 7 days online (U howto:120-121).

## Contradictions between notes

| # | Topic | Side supported |
|---|---|---|
| 1 | DP wiring: 03 "identical" vs 06 "unknown/check" (04 "verify") | 03 |
| 2 | Touch: S6SY792 (03) vs s6sy761 (02 table, A STATUS) | S6SY792 is the chip; s6sy761 is the driver |
| 3 | USB host: 03 "not proven, USB 2.0 only" vs 06/02 "U's dock at 940 Mbit/s" | A's mainline has since enumerated a USB mass-storage device in xhci host mode (#255 pmsg), so 03:120 and 06:105 ("not proven", "no USB device enumerated") are stale. USB3 and a dock at 940 Mbit/s need U patch 0001 (project claim) |
| 4 | B's DTS: v112 (06 cites; B docs) vs v113 (04) | 04: `tools/build.sh:481` compiles v113; docs are stale |
| 5 | #320 device: Pinebook Pro (06, 03) vs PinePhone Pro (05) | Both: title PinePhone Pro, working-override comment is Pinebook Pro |
| 6 | `Rosentti/android_device_samsung_p3s`: listed (01) vs empty (05) | 05 |
| 7 | Latest patch January 2026 (06, from U) vs latest build HZC2 (05) | 05 (version.xml) |
| 8 | Root: 05 flashes Magisk first; 06/U flash only `boot` | 06/U for the A path; root only needed for pre-wipe dumps |
| 9 | When Knox trips: unlock (06) vs Magisk flash (05) | Magisk page supports 05 for Magisk; unlock-time trip UNPROVEN here |
| 10 | cpif-p3s origin: "not stated" (04) vs shared with U (06) | 06 adds information; blob equality not re-checked |
| 11 | DSC: 03:41 t2s driver "cannot be assumed to fit" vs 06:70 "DSC is not the obstacle" | Compatible; untested on p3s (claim e) |
| 12 | Fingerprint: 04:107 "p3s likely differs" from t2s QBT2608 optical vs 03 and A STATUS "QBT2608 ultrasonic" | A STATUS names the same QBT2608 as ultrasonic; type/difference not independently checked |
| 13 | postmarketOS wiki "not booting" vs working ports (02) | Page still says so; A/U evidence says stale |

## Checked and sound
Claims above; A compare/branch/issue state; A STATUS.md; U README/howto/patch list; niri source and wiki; Mesa and torvalds sources; stock p3s (r02, r16-r22) and t2s r22 overlays; tadiphone boot info; Samsung version.xml; Magisk page. Also resolve: the o1s wiki page, pulpoff/linux-beyond0lte, EithanAsulin and Redminote11tech repos; `Rosentti/android_vendor_samsung_p3s` is empty too.

## Not checked
- SammyGuru page (HTTP 406).
- Note line-number citations other than those quoted above (e.g. most of note 04's 0100/DPdrv lines, note 01's part table).
- B's DP_OUT/audio/performance numbers (25.9 ms copy, 15-20 fps); Smithay `primary_gpu` and Mesa `kmsro_drm_winsys.c` paths; p3s bootloader DECON window.
- B's S21md DSC line; p3s devid 0x3792; cpif blob hashes; shared SoC dtsi displayport/PHY nodes; panel 0x-level init compatibility.
- Arch package versions in note 05; samloader behaviour on G998B.
- Truncated names like `.../universal2100` and repos named only in prose without owner.

## Verdict
The notes hold up. No lettered claim is materially wrong; the open items (niri on simpledrm, DP video on G998B, unlock on binary J, fix untested in host role) must be carried into any plan as unknowns, and findings 1, 4 and 5 addressed.

VERDICT: approve
