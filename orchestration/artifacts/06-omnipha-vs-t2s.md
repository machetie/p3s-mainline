# omnipha (A) vs t2s-mainline-linux (B) for SM-G998B: base choice for Arch ARM + niri + USB-C display

Date: 2026-12-22. Read-only analysis; nothing was built, flashed or executed from any repo.

Repos: A = `omnipha/linux-samsung-s21-exynos2100` (main `c3f0fc2bf`, 2026-12-18; last push 2026-12-21). B = `jimmycarles9991-glitch/t2s-mainline-linux` (HEAD `46e6a90`). U = `papadopouloskyriakos/unboundsrv` (`2a2161de9`, 2026-12-21). Keel = `omnipha/keel`. niri = `niri-wm/niri` main `e94de141` (YaLTeR/niri redirects there).

Labels: **[source]** read in code/config; **[log]** measurement recorded by a project in an issue or doc (not reproduced here); **[README]** project claim; **[inferred]** my reasoning; **UNVERIFIED** not established.

## 1. Bootable commit of A

**Short answer: main has a proven bug that leaves the phone without storage, USB and WLAN whenever the Type-C controller reports host role at boot. Pinning v103 does not avoid it.**

- #255 is still OPEN. The hanging image was built from `ecaf17bf2`; the fix is `b35408fd2`. Both are on branch `feat/cp-ipc-252` only (compare API: `ecaf17bf2` is 20 commits ahead of main, `b35408fd2` 21; branch is 41 ahead). No open PR. [source]
- Cause [log + source, #255 comments 12:11Z and 12:19Z on 2026-12-20]: `init` loads the UFS modules only `if [ "${GADGET_STATUS}" = "0" ]`. When `max77705_typec.c:268-269` sees `dfp=1` it puts `dwc3` in host role, there is no UDC, status is 2, storage never loads and the phone stays silently in rescue. `pmsg-ramoops` showed exactly this on 2026-12-19. Why the port reported host role while cabled to a PC or charger is not explained; a dock would be expected to do it [inferred]. The same comment says an independent early hang in that build was not ruled out before the fixed build booted.
- The same gate at `init:489` and `CONFIG_SCSI_UFS_EXYNOS=m` exist at main, at `4e96a5b7b` (v103) and at `352f6637c`. [source] So all three have the latent bug.
- Caveat [log, comment 12:52Z]: the fixed build `b35408fd2` booted, but with the port in device mode (`dfp=0`); the host-role path was not re-tested.
- #254 (merged, main `c3f0fc2bf`) adds a boot-inert modem driver; `86a3fd973` was booted on the device [log, #252 Step 6]. #252 is modem bring-up, open. Its CP boot attempt once caused an SError panic, only when triggered by hand through sysfs.
- v103 = `4e96a5b7b` is the build STATUS.md measures (`Documentation/p3s/STATUS.md`).
- Third-party pin: U builds on A `352f6637c` (2026-12-10, ancestor of main, 143 commits behind) plus 4 patches (`U docs/howto.md` section 4). [source]
- No tags, no releases, 0 Actions artifacts (API). So no prebuilt boot images are published.

## 2. Internal display under niri

### keel
- Keel is a fork of phoc v0.59.0, built on **wlroots** 0.20 (`keel/DOWNSTREAM.md`, `keel/meson.build:72`). Not Smithay. [source]
- A presents this way: simpledrm KMS card for scanout, `WLR_RENDERER=gles2` with `WLR_RENDER_DRM_DEVICE=/dev/dri/renderD128` for Panfrost (`A docs/p3s-gpu-headless-wayland.md` section 3), with pixman fallback. [source/doc] A logged `card0` = panfrost, `card1` = simple-framebuffer 1440x3200 (#205). [log]
- B independently showed wlroots (`cage`) compositing on Mali and scanning out through simpledrm, "smooth" (`B docs/S21_Exynos2100.md` section 11.34). [log] That needed a simpledrm 64-byte dumb-pitch patch because 1080x4 = 4320 is unaligned (0100 patch, `simpledrm.c` hunk). At 1440 px, 1440x4 = 5760 = 90x64, so the Ultra should not need it [inferred].
- Vblank was not a blocker for wlroots [log, same section].
- Cost of simpledrm: its CPU copy took 25.9 ms per `SetCrtc` at 1080x2400 on t2s, with about 38 fps zero-copy render (`B docs/S21_Exynos2100.md` status summary of sections 11.32-11.33). [log] 1440x3200 is 1.8x the pixels and A has no cpufreq, so full-screen updates on the Ultra are likely slow (about 47 ms per full copy if it scales linearly), not merely tearing [inferred]. Damage-limited updates would cost less.

### niri: **expected to work with a patched Mesa; not demonstrated on any device**

Path traced in source:

1. Primary GPU: Smithay `ac5991ed` `backend/udev.rs` `primary_gpu` picks `boot_vga`, else the first card that has a render node. That is the Panfrost card, so `primary_render_node` = renderD128 even with no config. [source]
2. The Panfrost card has no KMS, so adding it as an output device should fail with the warning "display-only devices may not work" (`niri src/backend/tty.rs:558-561`). [inferred]
3. For the simpledrm card niri calls `GbmDevice::new` then creates EGL on it (`tty.rs` `device_added`). Mesa treats an unknown KMS driver as `kmsro` (`pipe_loader_drm.c:182-184`), picks a platform render device including panfrost (`pipe_loader_drm.c:405-432`), and Panfrost allocates dumb buffers on the KMS card (`kmsro_drm_winsys.c`, `panfrost_create_kms_dumb_buffer_for_resource`). [source]
4. EGL reports the Panfrost render node, which equals the primary, so the renderer is initialised from the simpledrm card (`tty.rs:846-852`). [inferred from source]
5. Formats: niri asks for ARGB8888/ABGR2101010/ABGR8888 (`tty.rs:76-80`) and relies on Smithay's opaque fallback to XRGB (`compositor/mod.rs` returns `is_opaque`). [source; fallback to simpledrm's formats not run]

Upstream history: split render/display support was added after niri issue #151 (closed; reports of working on RPi5, RPi and M2). In #320, a user ran niri on a Pinebook Pro (display-only KMS card `card0` plus Panfrost GPU `card1`) by setting `render-drm-device "/dev/dri/card1"`, the GPU card [log, samueldr's comment]. So the split KMS + Panfrost arrangement does work with niri on that hardware. #320 is still open because it needs the override. What remains unshown is specific to simpledrm: GBM creation on it, no real vblank, and the shadow copy. #4647 is a different problem (simpledrm being removed by a real driver).

Config:

```
debug {
    render-drm-device "/dev/dri/renderD128"
}
```

This should match the default. **Do not point it at the simpledrm card**: that card has no render node, so niri would set primary = that card while EGL reports renderD128, and no primary renderer would be created [inferred from `tty.rs:846`, `2928-2960`].

Conditions and risks:
- **Patched Mesa is mandatory.** Upstream Mesa main has no model entry for GPU ID 0x9202 (`src/panfrost/model/pan_model.c` lists only 9.0.1, 9.0.3, 9.2.4 among early Valhall). A carries `p3s-rescue/mesa/mesa-25.0.7-panfrost-add-Mali-G78.patch`; B uses a patched 26.2.4 in `/opt/mesa-g78`. Arch needs a rebuilt `mesa` package.
- **niri has no software fallback**: software EGL is rejected (`tty.rs:814-821`). No Panfrost means no picture.
- A's GPU is opt-in (`p3s-gpu-init --target 4`); niri must start after renderD128 exists.
- B noted `gbm_create_device failed` on the simpledrm card inside cage and read it as "simpledrm has no GBM" (section 11.34, marked inference there). If that is true in a matched Mesa install, niri fails here, because it needs `GbmDevice::new` to succeed while wlroots can fall back to dumb buffers. Mesa source suggests it should succeed via kmsro; a mismatched `/opt/mesa-g78` GBM backend path is a likely cause [UNVERIFIED]. This is the first thing to test.
- simpledrm has no vblank code in A's tree (none in `simpledrm.c` / `drm_sysfb_helper.h`), so flips complete immediately; expect uncapped or odd frame pacing and tearing [inferred].

If niri fails: the kernel needs a real KMS driver with GEM (DMA or shmem) and PRIME import, like B's `exynos2100_scanout` (`DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC`, `DRM_GEM_DMA_DRIVER_OPS`). That driver is still a render-less KMS device, so Mesa uses the same kmsro path with it.

## 3. Lifting B's scanout and DP-out onto A

**Short answer: feasible, mostly a port of two self-contained drivers. Kernel versions are nearly identical. The panel half is t2s-specific; DSC is not the obstacle.**

### Kernel bases
- B pins `e767a4ea70a3`: 2026-10-03 mainline merge, Makefile says **7.3.0-rc5** (read from `gregkh/linux` at that SHA). A is **7.3.0** (A `Makefile`). Small API distance.

### DSC (correcting the premise)
- The t2s panel also runs **with DSC**: 1080x2400, two slices of 540x120 (`B docs/S21_Exynos2100.md:2757`; `kernel/dts/exynos2100-t2s-firstlight-v112.dts:32`).
- B's driver does not produce compressed data. It only changes the DPP DMA base and size under the DECON/DSC/DSIM setup left by the bootloader; DSC happens downstream of the framebuffer [inferred from `scanout.c`: writes `DMA_BASEADDR_Y8`, `DMA_SRC_SIZE`]. On panel re-enable it re-sends `DSC_PRA` and a hard-coded 1080x2400 PPS plus the s6e3fab DCS sequence (`exynos2100_scanout.c`, `x2100_dsim_*`, in patch 0100).
- **A already has the p3s panel data.** `drivers/video/backlight/exynos_dsim_bl.c` holds `s6e3had_wqhd_pps[128]` (line 306) and, per its header and `docs/p3s-display-blank-129.md`, the DSC/PPS re-init, sleep-in/out, FPS and calibration sequences, verified through wake cycles on mb011. It assumes boot firmware and simpledrm have set up DSIM0 and DECON0 [source]. So do not port `t2s_s6e3fab_bl.c` or B's panel tables: keep A's driver as the panel owner.
- Still to measure: which DPP channel / DECON window the p3s bootloader scans out. UNVERIFIED on p3s.

### Component comparison

| Area | A | B | Port note |
|---|---|---|---|
| ACPM / PMIC | DT `samsung,exynos2100-acpm-ipc`, `s2mps23/24-acpm-regulator` (`exynos2100.dtsi:187-202`), `s2mps2x-acpm-regulator.c`, `rtc-s2mps23-acpm.c` | patch `0003-acpm-exynos2100.patch` plus `drivers/acpm-pmic/t2s_*.c` | Keep A. Do not port B's. |
| CPU frequency | none (#203); U patch 0002 adds `exynos2100-acpm-cpufreq` + thermal | `t2s_acpm_cpufreq.c` | Use U's patch. |
| Display | simpledrm + `exynos_dsim_bl` (maps DSIM `0x19ec0000`) | `exynos2100_scanout.c` (DECON `0x19f00000`, DPP `0x19cb1000`, DSIM `0x19ec0000`) + `t2s_s6e3fab_bl.c` | B already plain-`ioremap`s DSIM to coexist with a backlight driver. Keep A's driver for all panel commands; the scanout driver should not send its own (A also writes DECON trigger registers, so coordinate). |
| Type-C | mainline `max77705_typec.c` (sink/role/PD); U patch 0001 adds DP alt-mode VDMs | `t2s_max77705_muic.c` | **Conflict.** Do not load B's MUIC driver beside A's. Extend A's driver (with U's patch) and hook B's DP driver to it. |
| USB / combo PHY | `phy-exynos5-usbdrd` (A caps at high-speed; U 0001 enables SuperSpeed) | `t2s_usbphy.c` owns the PHY | **Conflict.** The DP lanes are in the same combo PHY; B's DP notes require coordination with the USB PHY owner (`docs/DP_OUT.md`, `-EBUSY` note). Must be integrated into A's PHY driver. |
| Clocks / power | `clk-exynos2100.c` in tree | relies on bootloader-left clocks, `clk_ignore_unused pd_ignore_unused` | A must not gate DECON/DPP/DSIM/DP clocks or power domains; use the same boot args or claim them. |
| Memory | `framebuffer@fa000000`, 1440x3200x4 `no-map` (p3s.dts:324) | `fb_scanout` `shared-dma-pool` at `0xfa000000`, grown 64 to 96 MB; no SysMMU | New reserved region needed in p3s DT, checked against p3s reservations. |

### SoC-generic (reusable)
DECON/DPP/DSIM register layouts and flip/IRQ logic (SPI 249/250), DRM GEM-DMA plumbing and vblank handling; DECON2/DPP2 to DP routing; DP link/AUX/EDID/training code and PHY window `0x10AE0000`; PMU `0x730` DP isolation.

### t2s-specific (must change)
`W 1080` / `H 2400`; PPS and panel DCS tables (replace with calls into A's panel driver); 60/120 Hz opcodes; XRGB8888-only; reserved memory; DPP channel/window as found on t2s; DP GPIOs `gpm17-0`, `gpp12-0`, `gpp13-3` (check in p3s stock DT).

Memory on p3s: one 1440x3200 buffer is about 18.4 MB (10.4 MB on t2s), and mutter exhausted 64 MB on t2s. A region starting at `0xfa000000` can be at most 80 MB, because `log_bcm_llc_ppc@ff000000` sits just above (A `p3s.dts`). B's driver also rejects buffers above 4 GiB. So a larger pool must be reserved elsewhere below 4 GiB, not grown from the framebuffer base as on t2s [source + inferred].

### State of B's DP-out (`docs/DP_OUT.md`, [log])
Picture and DRM connector work; live flips work after a manual CRTC with its own vblank counter; fixed 1920x1080 XRGB8888; about 15-20 fps window dragging attributed to software rendering; toggling DP to primary hangs the kernel; "DRM connector" history includes panel 120 Hz regressions. Treat as working prototype, not finished.

## 4. External display under niri

- In B the DP connector is on the **same DRM device** as the panel: a second pipe (`conn2`) in `struct x2100` (`exynos2100_scanout.c`). niri handles this as ordinary multi-output [inferred].
- niri also supports several DRM devices. A DP-only KMS platform driver beside simpledrm would get a renderer through the same kmsro path as section 2 [inferred]. That would allow DP without first replacing the panel path.
- Disable/enable cycles are where B hangs (DP primary toggle), and niri does disable outputs; test this.

### DisplayLink fallback
- A: `CONFIG_USB_XHCI_HCD=y`; `CONFIG_DRM_UDL` is not set; DT caps USB at high-speed. #217 (closed) measured role switching but not device enumeration in host mode. #219 (closed) is about audio; it confirms no USB device had been enumerated on A.
- U patch 0001 gives USB3 host; `U docs/howto.md` reports a dock with Ethernet at about 940 Mbit/s on A `352f6637c`. So USB host works with that patch [log].
- **niri should treat DisplayLink like the simpledrm card** [inferred from source, not run]: Mesa classes every non-PCI device as platform (`pipe_loader_drm.c:128-134`), so udl (USB) and evdi (a platform driver, `evdi_platform_drv.c`) both fall to `kmsro` and pair with Panfrost. niri then gets a render node for them (`tty.rs:1189` mentions this shared-render-node case for Asahi DisplayLink). No niri patch is expected to be needed.
- `B docs/DP_OUT.md` says `udl` supports DL-3x50/DL-6950 dongles. I believe this is wrong (mainline `udl` covers the old USB 2.0 DL-1xx family; newer chips need `evdi` plus DisplayLink's proprietary daemon). The Kconfig text does not list chip families, so this is from my background knowledge: UNVERIFIED.

## 5. Board revision

- **A does not use the bootloader's DTB or DTBO.** The DTB is built into the kernel (`CONFIG_BUILTIN_DTB`; `package-bootimg.sh` prints "dtb ... (embedded via CONFIG_BUILTIN_DTB)" and passes no `--dtb` to `mkbootimg`), so the bootloader's revision-based DTBO selection has no effect on the Linux device tree [source]. One fixed tree serves every revision. `CONFIG_CMDLINE_FORCE=y` also means the bootloader command line is ignored, so extra boot arguments go in the defconfig. G998B units are sold with 12 or 16 GB (background knowledge, UNVERIFIED), so a 12 GiB map should be safe but would leave memory unused on a 16 GB unit.
- Its header says the memory map and framebuffer were "verified from live TWRP DTB (/sys/firmware/fdt) and /proc/iomem on unit mb011 (12 GiB DRAM)". No revision is stated and I found no `hw_rev` selection. Because memory is hard-coded from that unit, check DRAM size and reserved regions on the owner's phone.
- A's work references the stock DTBO entry family `SAMSUNG,P3S_EUR_OPENX` with 8 blobs (#205), and #252's SMC analysis cites `p3s_eur_openx_w01_r22.dts` from a vendor tree. Which entry matches mb011 is not recorded in what I read.
- Hardware revision hard-coded elsewhere: only the modem module's `hw_rev` parameter (`cpif-p3s/p3s_main.c:51-54`, default 0).
- A's README warns support differs by model and hardware revision; results are from 1 unit.
- How the owner reads the revision on stock Android (all **UNVERIFIED**, none found in any repo): `adb shell getprop ro.boot.hardware.revision`, `getprop ro.revision`, `getprop ro.boot.revision`; with root, `cat /proc/cmdline` (look for `revision`/`hw_rev`) and `/proc/device-tree/` (`model`, `compatible`, any `dtbo` index such as `ro.boot.dtbo_idx`). Download-mode screen content is also UNVERIFIED. Capturing `/sys/firmware/fdt` and `/proc/iomem` (root or TWRP) is what A itself used.

## 6. Storage, install, restore

### A
- Rootfs is an ext4 image labelled `p3s-root` (default 6 GiB, `build-rootfs.sh:91`) written raw over `userdata` (`sda34`) by `p3s-flash-rootfs`; found strictly by GPT PARTLABEL (`p3s-find-userdata`). The script verifies checksum and label readback. **Android data is destroyed.** [source] No first-boot filesystem grow was found in A's `build-rootfs.sh`, so expect to run `resize2fs` yourself.
- Boot image: Android header v3 with AVB footer (`package-bootimg.sh`); only `boot` is flashed; `vbmeta`, `dtbo`, `vendor_boot`, `recovery` untouched (STATUS.md footer).
- "No installer and no verified stock-restore procedure" (STATUS.md, README).
- The initramfs syncs modules and firmware into the rootfs (`init` around lines 170-260), so an Arch ARM rootfs with `/sbin/init` and the right label should work [inferred; only Debian is built by A].

### B
- Keeps Android: userdata stays f2fs, rootfs is a loop file `/android/linux/rootfs.img` inside it (`rootfs/rootfs.sh.in:10-17`; `docs/PARTITIONS.md`). Android does not boot while `boot` holds Linux.
- Already targets **Arch Linux ARM** (`docs/build-and-flash.md` section 4, `tools/pushroot.sh`).
- Flashing is `adb` + `su` + `dd` to `boot` (`tools/flash.sh:19-25`), so it assumes rooted Android. Needs a stock `boot-stock.img` to pack.
- The loop-file idea could be moved to A to keep Android data (not tried; FBE/f2fs behaviour UNVERIFIED).

### U: path used on a real G998B (`docs/howto.md`)
- Firmware **`G998BXXSIHYK1`, Android 15, One UI 7**. "Do not update to One UI 8" (removes bootloader unlocking). No bootloader revision is stated separately. (The `I` in `XXSI` is conventionally the binary/bootloader revision: UNVERIFIED.) Samsung's last patch for S21 was January 2026 [README claim].
- Enable OEM unlocking; download mode = Vol Up + Vol Down while plugging in; long-press Vol Up to unlock (wipes, trips Knox). Boot Android once more, confirm OEM unlocking greyed out.
- Get stock firmware for the same version and region; keep `boot.img` with checksum.
- `heimdall print-pit` and `download-pit` as backup; `heimdall flash --BOOT boot.img`. "Failed to receive reboot confirmation" is harmless.
- Rescue shell over USB (`ssh root@198.51.100.2`); write rootfs with `gzip -1 -c img | ssh ... "gzip -dc | p3s-flash-rootfs - BYTES SHA256"`.
- Recovery: Vol Down in the 5 s menu; `systemctl reboot --reboot-argument=download`; update kernel by `dd` to `by-partlabel/boot`; forced reset Vol Down + Power 7 s.
- Restore: `heimdall flash --BOOT stock/boot.img`, then factory reset from stock recovery. **"Not exercised on this project."**
- Never write `EFS`, `SEC_EFS`, `CPEFS`, `BOOTLOADER`, `PARAM`, `UP_PARAM`, `RADIO`.

## 7. Lineage

- `maxxponyata-sys/linux-o1s`: mainline for the base S21 `o1s` (SM-G991B): ACPM, PMIC, touch, Mali via panfrost. Not a GitHub fork, not archived, last push 2026-11-14. A's docs credit it for reference patches (GPU coherency patches 0004/0009/0010 cited in `p3s-gpu-headless-wayland.md`).
- U is built on top of A (pinned `352f6637c` + patches + modules) and also links two postmarketOS S21 ports for flashing notes.
- Shared code B and U: `p3s-cpif`. Git blob hashes are identical for `p3s_main.c`, `link_device.c`, `p3s_cal_cp.c`; `p3s_board.c` differs (only these four compared).
- A has its own modem driver (`exynos-cpboot`), cross-checked against U's `link_device.c` (#252).
- B is otherwise independent of A (own pinned base, own `t2s_*` drivers); no shared-commit check was made.

## 8. Recommendation

**Base on A, borrow U's kernel patches, port B's display work last.** A is already p3s (memory map, touch, Wi-Fi, BT, backlight, GPU). B has the better display stack but for another panel and board.

### (i) niri on the internal panel
1. Unlock per section 6 on One UI 7 or older. Record firmware, `/proc/iomem`, `/sys/firmware/fdt`, DRAM size; save stock `boot.img`.
2. Kernel: A main `c3f0fc2bf` **plus the `init` hunk of `b35408fd2`** (building UFS `=y` instead might also avoid it; UNVERIFIED). Fallback: `352f6637c` + U's 4 patches. A third party has run that kernel, but with U's own rescue initramfs (`build-rescue.sh`), not A's `init`; if using A's `init`, apply the fix there too.
3. First boot with A's Debian rootfs as built, confirm keel on Panfrost on this unit. This separates hardware problems from Arch/niri problems.
4. Arch ARM rootfs labelled `p3s-root`; rebuild `mesa` with A's G78 patch; start `p3s-gpu-init` before the session.
5. Cheap gate before niri: check that GBM + EGL on the simpledrm card returns a Panfrost renderer (for example `kmscube -D /dev/dri/card1`, or `cage`/`sway` first).
6. niri with `render-drm-device "/dev/dri/renderD128"`. If GBM fails on simpledrm: stay on keel/sway, or patch niri, or bring step 9 forward.

### (ii) External display
7. Add U 0001 (USB3 host, DP alt-mode entry) and U 0002 (cpufreq + thermal; software-composited or multi-output use needs it). Whether they apply cleanly to current main is UNVERIFIED.
8. Optional early win: DisplayLink (`evdi` for DL-3x00 and newer, `udl` for old USB 2.0 adapters). No niri patch expected. Needs the U 0001 USB host work and hardware to test.
9. Native DP, in this order: (a) combo-PHY/AUX/EDID/link training from `t2s_dp_probe.c`, integrated with A's usbdrd PHY and typec driver; (b) DECON2/DPP2 picture as a DP-only KMS device with its own reserved memory; (c) only then merge in the DECON0 panel pipe, using A's panel driver for DSC/DCS, replacing simpledrm (vsync, DPMS, one DRM device).

### Biggest unknowns
- Whether niri's `GbmDevice`/EGL works on simpledrm via kmsro (never shown).
- p3s bootloader DECON window/DPP channel.
- USB3/DP sharing of the combo PHY and MAX77705 ownership when merging B and U changes.
- Whether p3s DP GPIOs, SBU/AUX switches match t2s; DP on p3s has never been tried in anything I read.
- DP S2MPU/hypervisor restrictions on p3s bootloader.
- Owner's board revision and DRAM variant versus mb011.
- Stock restore has not been exercised by either A or U.
- No suspend on A; battery behaviour and heat without cpufreq.

## Method limits
The A recursive tree listing returned by the API was truncated, so A file absence claims rest on direct content reads, not the listing. B's 0100 patch and docs were read selectively.

## Could not access
- none. (Some first attempts used wrong paths or the old niri repo name; the items used above were then read at the correct locations.)
