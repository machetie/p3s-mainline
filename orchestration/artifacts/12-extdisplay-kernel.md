# 12 - External-display kernel variant (v103-extdisp)

Nothing here has been booted. No phone was touched.

## 1. Patches (unboundsrv)
Source: github.com/papadopouloskyriakos/unboundsrv, commit `2a2161de98509c598eff0aab61029253b2a9fd70` (2026-12-21), directory `patches/`. Saved in `patches/unboundsrv/` with `SOURCE` (commit + sha256). All four were read in full. All are plain kernel source diffs (C, Kconfig, Makefile, DTS): no scripts, host code or binaries. No mail headers, so `git apply`, not `git am`.

| Patch | sha256 | Changes |
|---|---|---|
| 0001 usb3 + DP alt-mode entry | `efbdc5b923bb6daee7ea2838da6fd91f705929900458bcc7af28fab7b320950a` | p3s DTS: `usb_dwc3` gets the USB3 PHY, `maximum-speed="super-speed"`. `phy-exynos5-usbdrd.c`: post-lock tune; re-runs pipe3 init when cable orientation changes. `max77705_typec.c`: sends DP VDMs itself (below). |
| 0002 cpufreq + thermal | `a6c1bb594fb78b904da1eafcedcf028a4a81592ed42a845e7aff30c97ccb18ab` | New `exynos2100-acpm-cpufreq` driver (little to 2.21 GHz, mid/prime capped at 2.08 GHz); new ACPM thermal driver; thermal zones and `#cooling-cells` in `exynos2100.dtsi`. |
| 0003 watchdog | `1841047336e1890f4abc2dd083b7e16a842c97c90c8d1d760bb3aafbad357423` | `s3c2410_wdt.c` exynos2100 variant; watchdog node at 0x10050000 (30 s). |
| 0004 RTC + UWB SPI | `009ed858e6a247ca36f45f3c35a19db7211ac772dda351ae5a33075ac8fad486` | S2MPS23 ACPM RTC driver and node; bit-banged `spi-gpio` node for the UWB chip. |

## 2. Applied tree
`src/wt-extdisp`, branch `extdisp`, base `4e96a5b7b`, local commits by `p3s-port`, not pushed.

| Commit | Content | Result |
|---|---|---|
| `450d51880` | 0001 | Applied whole. The pre-image blobs of both C files (`e2bc688d5`, `143046203`) are identical to v103, so they match what unboundsrv patched. DTS hunk offset 17 lines. |
| `4c835ad73` | 0002 minus `drivers/thermal/samsung/*` | **Deviation.** v103 already has `CONFIG_EXYNOS_ACPM_THERMAL` (`exynos_acpm_tmu.c`, same compatible `samsung,exynos2100-acpm-tmu`). Dropped: the `Kconfig` hunk `@@ -10,3 +10,12 @@` (second `config EXYNOS_ACPM_THERMAL`), the `Makefile` hunk `@@ -4,3 +4,4 @@`, and the new file `exynos-acpm-thermal.c`. The in-tree driver polls, takes `acpm-ipc-channel = <9>` from the p3s DTS, has 7 zones. |
| `04745f08c` | 0003 | Applied whole. `S3C2410_WATCHDOG` is not available in this config, so nothing runs. |
| `83fb31ede` | own reconciliation of 0002 | **Not from upstream; review it.** The p3s DTS already had `thermal-zones`. Merged with 0002, `g3d-thermal` and `gpu-thermal` would both claim sensor 3 (GPU cooling lost), and the board's `polling-delay = <0>` would stop the CPU cooling maps being polled. Commit deletes `g3d-thermal` and sets 50/1000 ms on big/mid/little. |
| not applied | 0004 | `git apply --check` fails: `drivers/rtc/rtc-s2mps23-acpm.c: already exists` (RTC is already in tree, `=y`, node under `&main_pmic`; the patch's node under `&acpm_ipc` would add a second one). Against pristine v103 its `exynos2100.dtsi` hunk `@@ -1462` also fails. The only other content is UWB, unrelated to display. |

## 3. Config (`build/v103-extdisp/.config`)
Full delta from v103: `build/v103-extdisp/config.diff`.

- Set `=y`: `USB_XHCI_HCD`, `USB_XHCI_PLATFORM` (both already y), `TYPEC_DP_ALTMODE`, `CPU_FREQ`, `ARM_EXYNOS2100_ACPM_CPUFREQ`, `CPU_THERMAL`, `CPU_FREQ_THERMAL`, `CPU_FREQ_GOV_SCHEDUTIL` (default governor), `HID_MULTITOUCH`, `BLK_DEV_LOOP`, `INPUT_UINPUT` (already y). `EXYNOS_ACPM_THERMAL` already y.
- Set `=m`: `DRM_UDL`.
- Requested but unset: `DRM_DISPLAY_DP_HELPER`. It exists (`drivers/gpu/drm/display/Kconfig:43`) as a prompt-less bool and nothing enabled selects it.
- Unavailable: `S3C2410_WATCHDOG` (not requested; 0003 stays inert).
- `TYPEC_DP_ALTMODE` is set but **binds to nothing** on p3s (section 5).

## 4. Build
`make -C src/wt-extdisp O=$PWD/build/v103-extdisp ARCH=arm64 LLVM=1 -j8 Image dtbs modules`: `MAKE_EXIT=0`, log `build/v103-extdisp/build.log`. Same clang as slice A.

| Output | Bytes | sha256 |
|---|---:|---|
| `arch/arm64/boot/Image` | 14981632 | `2edda6475e478ab35d6f570573ed43672cb0add2e19e62dd4ee4a00c5abf64c8` |
| `arch/arm64/boot/dts/exynos/exynos2100-p3s.dtb` | 37703 | `7de03ac38d260eaf13a279a42c5a2a7116f71a356f002ed97ff6d2b3d96e462d` |

- `file`: `Linux kernel ARM64 boot executable Image, little-endian, 4K pages`. Release `7.3.0-p3s-rescue+`.
- Warnings: 1, the same `-Wcomment` at `exynos2100-p3s.dts:91` as `build/v103/build.log`. No new ones.
- 17 modules (v103's 16 plus `drivers/gpu/drm/udl/udl.ko`): list in `build/v103-extdisp/modules.list`, hashes in `modules.sha256`.
- Decompiled DTB: big/mid/little zones polled at 50/1000 ms, `gpu-thermal` on sensor 3, no `g3d-thermal`; `usb@10e00000` has `usb3-phy` and `super-speed`.

## 5. Native DisplayPort: porting analysis (no code)

### What 0001 actually provides
`max77705_typec.c` sends Discover Identity, SVIDs, Modes, Enter, DP Status, DP Configure through the MAX77705 mailbox, 3 s after becoming **data host while power sink**. It does **not** register a typec altmode (`typec_register_altmode`), create a typec mux state, send any HPD or hotplug notification, or export a symbol; the DP Status reply is discarded. A DP driver has nothing to bind to. `fw_init` also writes `USBC_REG_VDM_INT_M = 0xff`, masking VDM interrupts, so partner Attention messages (the HPD carrier) are not received. Its only outputs are dmesg and `/sys/kernel/debug/max77705-typec/state` (`altmode N dp_modes X`).

Behaviour to know:
- Module parameter `dp_altmode` defaults to 1: entry is skipped if any USB device enumerated. For a dock with USB devices write `2` to `/sys/module/max77705_typec/parameters/dp_altmode` before plugging (the command line is forced, so it cannot come from the bootloader).
- Pin D is preferred (2 DP lanes + USB3), else C.
- `altmode 7` is set even when DP Configure failed or no pin matched; check dmesg too.
- When the phone is the power **source** (passive adapter) the work does not run; the patch says the firmware then does discovery itself. UNVERIFIED, and no DP state is read back in that case.
- Pending work is not cancelled on unplug.

### Work list: `t2s_dp_probe.c` onto this tree
t2s source: scratchpad clone at `46e6a90`, `kernel/drivers/dp-out/t2s_dp_probe.c`.

| # | t2s function / registers | Target here | Work |
|---|---|---|---|
| 1 | `t2s_dp_release_isolation` (PMU `0x15860000+0x730` bit0) | `phy-exynos5-usbdrd.c` | Already done by the PHY driver (`EXYNOS2100_PHY_CTRL_USBDP 0x730`). Do not add a second writer. |
| 2 | `dp->phy` window `0x10AE0000` | same, `reg_pma` (DT "pma", `0x10ae0000` 0x2800) | Same registers, already mapped. DP PHY code must live in this driver (under `phy_mutex`), exported as a DP PHY (second `#phy-cells` type or `phy_configure_opts_dp`), not a second `ioremap`. |
| 3 | `t2s_dp_phy_setting`: CMN0008 AUX_EN (0x20), CMN000A (0x28), CMN0189/005E/0194/00B1, 00AC-00AD dividers (0x2B0-0x2BC), CMN0105, CMN0051 ROPLL_EN; `t2s_dp_phy_init` CMN00BD (0x2f4) | same | Add. Note `exynos5_usbdrd_gs101_pipe3_init` forces AUX **off** (CMN0008 override), and 0001 re-runs it on every orientation change, so AUX setup must follow each pipe3 init. |
| 4 | Lane mux CMN00B8/00B9 (0x2E0/0x2E4): 0xC or 0x3 | `exynos5_usbdrd_usbdp_g2_v4_pma_lane_mux_sel` | CMN00B8 is already set to the same values from typec orientation. Add CMN00B9 lane enable; keep the two orientation sources (typec vs `usb-dir` GPIO) from disagreeing. |
| 5 | `t2s_dp_phy_mode_setting` (TRSV0413 0x104c, 0813 0x204c) | same | `lane_mux_sel` already writes TRSV0413 as a USB setting; DP mode needs its own values. |
| 6 | `t2s_dp_pma_default_sfr_update`, `..lane_mux_sel`, `..combo_enable`, `..check_pll_lock`, `..check_cdr_lock`, `t2s_dp_ctrl_pma_rst_release` | same | Compare with `gs101_tunes_pipe3_*`; a DP bring-up must not reset the live USB3 lanes (t2s runs on a high-speed-only PHY owner; SuperSpeed plus DP coexistence is untested anywhere read). |
| 7 | PCS/link lane map `ctrl+0x3004` (0x2310 / 0x1023), function enables 0x14/0x1c/0x20 | new DP controller driver at `0x10AB0000` | Port. |
| 8 | AUX (`0x1000`-`0x1040`): `t2s_dp_aux_xfer_once`, `t2s_dp_aux_read`, `t2s_dp_edid_read_block` | same new driver | Wrap as `struct drm_dp_aux`; selects `DRM_DISPLAY_DP_HELPER`, giving EDID and DPCD helpers. PN_INV = sbu_sel XOR usb_dir. |
| 9 | `t2s_dp_train`, `t2s_dp_phy_tune_lane`, `t2s_dp_apply_levels` | controller + PHY driver | Training in the controller; voltage and pre-emphasis through `phy_configure`. |
| 10 | GPIOs `aux-sw-oe` gpp13-3, `sbu-sw-sel` gpp12-0, `usb-dir` gpm17-0 | p3s DTS | Confirmed identical in the p3s stock DT (`dp,aux_sw_oe`, `dp,sbu_sw_sel`, `dp,usb_con_sel`) and t2s stock DT. |
| 11 | `t2s_max77705_muic.c`: CTRLREG3 `lock_error_en` clear (op 0x1C/0x1D), `SRCCAP_REQUEST`, `SET_ALTERNATEMODE 0x03`, VDM retry, `GET_VDM_RESP` 0x4B | `max77705_typec.c` | 0x03 is already sent; the VDMs exist in 0001. `lock_error_en` is not touched here. Add only if on-device VDMs fail. Do not load the t2s MUIC driver beside this one. |
| 12 | `t2s_muic_dp_connected` (true at any PD contract) | `max77705_typec.c` | Do not copy. Replace with real state: register a port and partner DP altmode, or call `drm_connector_oob_hotplug_event()` after a successful Configure and on detach. `TYPEC_DP_ALTMODE` already selects `DRM_AUX_HPD_BRIDGE`, so registering a real DP altmode is the standard binding route; Attention must be unmasked for HPD. |
| 13 | `t2s_dp_video_config_1080p60`, `..vidcfg_p0-p3`, `..decon2_setup`, `..route_decon2_dp`, `..sysmmu_bypass`, `t2s_dp_ext_*` | new KMS driver | Phase 2. `t2s_dp_ext_*` is glue to the t2s scanout driver; replace with a normal DRM encoder, CRTC and connector. |

### DT nodes and memory for a DP-only KMS device on p3s
- `displayport@10ab0000`: ctrl `0x10ab0000`; decon2 `0x19f02000`; decon-sub `0x19f20000`; dpp2 `0x19cb2000`, `0x19cd2000`; windows `0x19f10000`, `0x19f50000`; `power-domains` `pd_dpub` / `pd_dpuf0` (both already in `exynos2100.dtsi`); clocks from `cmu_dpub` / `cmu_dpuf0`; `phys = <&usbdrd_phy ...>`; the three GPIOs; an OF graph or property linking it to the MAX77705 connector. Do not copy t2s's `cmu-*` and `combo-ctrl` reg entries: clocks and PHY have owners here.
- Stock source for the node: vendor [`exynos2100-dpu.dtsi`](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/lineage-23.2/arch/arm64/boot/dts/exynos/vendor/exynos2100-dpu.dtsi) `displayport@0x10AB0000`: regs `0x10ab0000` (0x6da8) and `0x10ae0000` (0x263c), interrupt `INTREQ__DP_LINK` (t2s notes give SPI 345), clock `GATE_DPUB_QCH` (so the controller is clocked from DPUB, not HSI0), iommus on DPUF0 and DPUF1 sysmmus. The p3s stock overlay only adds GPIOs and pinctrl (`aux-oe`, `sbu-sel`: copy both). DECON2 interrupts are needed for vblank; t2s polls.
- The forced command line has no `clk_ignore_unused` or `pd_ignore_unused`, so a DP driver must claim its clocks and power domains itself.
- t2s writes the DPUF0 sysmmus into bypass. This tree's DT has a `samsung,sysmmu-v8` node (audio), but `grep -rl sysmmu-v8 drivers/` finds no driver, so bypass by register write is the only visible route.
- t2s needs an S2MPU SMC cycle (`exynos-s2mpu.c`) to power DPUB and have the DPU allowed to reach memory. Using `pd_dpub` may cover the power part. UNVERIFIED.
- Reserved memory: a `shared-dma-pool`, 32 MiB (three 1920x1080x4 buffers are about 25 MB), below 4 GiB. Candidate `0xfb400000`, between `framebuffer@fa000000` (ends `0xfb194000`) and `log_bcm_llc_ppc@ff000000`. UNVERIFIED that the gap is unused by firmware or reachable by the DPU: No reservation in that range appears in the stock overlay source checked, but the base stock DTB was not checked; check `/proc/iomem` and the stock FDT on the unit.

### First on-device experiment (AUX / EDID)
Needs a new debug-only addition (debugfs read of DPCD and EDID inside the PHY driver with a minimal mapping of `0x10ab0000`, items 3, 5, 7, 8, 10). This kernel cannot do it as built.

1. The USB-C port is taken by the dock, so `ttyGS0` is gone: have SSH over Wi-Fi or a pstore log first.
2. Externally powered USB-C dock with monitor attached. `echo 2 > /sys/module/max77705_typec/parameters/dp_altmode`, then plug.
3. Gate: dmesg shows `altmode: DisplayPort mode entered (modes ..., pin D)` with no `DP Configure failed`; `state` shows `altmode 7`. This step alone works with the kernel built here and is the first thing to run.
4. With the debug addition: read DPCD `0x00000`, 16 bytes, then EDID block 0 (I2C 0x50).
5. Pass: DPCD byte 0 is a revision (`11`, `12` or `14`; t2s read `12 14 c2 81`), byte 1 is a link rate (`06`/`0a`/`14`/`1e`); EDID is 128 bytes starting `00 ff ff ff ff ff ff 00` with byte sum 0 mod 256, and matches the monitor's vendor ID. Fail signature seen on t2s: `CMD_STATUS=2`, RX all `ff` (no reply: AUX/SBU mux or lane mux). A hang on first PHY or controller read means power or isolation.

### DisplayLink
- A USB touch monitor has `USB_HID`, `HID_GENERIC` and `HID_MULTITOUCH` all `y`.
- Old USB 2.0 adapters (DL-1x0/1x5): in-tree `udl`, built here as a module. Needs USB host enumeration to work (unproven on p3s) and a VBUS source or powered hub.
- DL-3xxx and newer: out-of-tree `evdi` module built against this exact kernel, plus Synaptics' proprietary `DisplayLinkManager`. An aarch64 build exists **according to the AUR packaging** (secondhand; vendor archive not downloaded): the [`displaylink` PKGBUILD](https://aur.archlinux.org/cgit/aur.git/plain/PKGBUILD?h=displaylink) 6.4 lists `aarch64` and installs from the `aarch64-linux-gnu` directory; [`evdi-dkms`](https://aur.archlinux.org/cgit/aur.git/plain/PKGBUILD?h=evdi-dkms) 1.15.1 lists `aarch64`. Whether evdi 1.15.1 compiles against 7.3 is UNVERIFIED. No kernel config change beyond module support and DRM is known to be needed.

## 6. Not verified
- Nothing is booted: USB3 enumeration, DP alt-mode entry, cpufreq, thermal trips, loop, multitouch.
- 0001 changes USB PHY bring-up, which also carries the `ttyGS0` rescue console. A regression there loses the console. Keep the plain v103 build as fallback.
- The Image keeps `CONFIG_INITRAMFS_FORCE=y` with an empty source: not flashable as built (see 09 and 10).
- The kernel release string matches v103's, so modules of the two builds must not be mixed.
- cpufreq and the thermal reconciliation change runtime behaviour; 110 C critical trips now shut the phone down on CPU zones. unboundsrv tested with its own thermal driver, not the in-tree one.
- Thermal hybrid: the in-tree TMU driver now registers ISP/NPU/CP zones and sends `tz_control(enable)` for them on first read. unboundsrv's driver did not send it by default and omnipha never had these zones, so nobody has run this combination.
- cpufreq is built in; with a forced command line and read-only (0444) parameters there is no boot-time opt-out (building it `=m` is the alternative). `83fb31ede` removed omnipha's DTS comment calling the ACPM DVFS IDs unverified; unboundsrv's driver says it was measured on an SM-G998B. Not checked here.
- Reverting: dropping `4c835ad73` and `83fb31ede` removes the cpufreq driver (and `CPU_FREQ` then has no driver) and restores omnipha's thermal zones.
- The t2s register transplant has never been run on p3s.
