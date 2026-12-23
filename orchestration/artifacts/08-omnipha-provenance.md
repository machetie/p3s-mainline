# 08 - omnipha/linux-samsung-s21-exynos2100: provenance and host-side safety

## Conclusion
**Host-side risk of a plain `make LLVM=1 ARCH=arm64 p3s_rescue_defconfig Image dtbs modules`: none found.**

- Nothing changed under `scripts/`, `tools/`, `usr/`, nor the root `Makefile`, `Kbuild` or `Kconfig`: the host build machinery is byte- and mode-identical to v7.3.
- In-tree Makefile changes are only `obj-$(CONFIG_...)`/dtb/object-list lines. New Kconfig entries have no `$(shell ...)`. No `hostprogs`, `cmd_`, `include` or `.incbin` additions. No binary files, no firmware blobs.
- Nothing in the in-tree delta references `p3s-rescue/`.
- This is a static review. Nothing was built or executed, and LLVM build success was not tested (their CI uses GCC, `.github/workflows/kernel-build.yml`).

The `p3s-rescue/` scripts are NOT covered by that verdict: several use sudo, SSH keys, the network or install persistent units (below). Target-side (on-phone) kernel code was not audited.

## Sources
| Item | Value |
|---|---|
| omnipha HEAD (main) | `c3f0fc2bf5ee687d576a8c8f0152fc7e88dec3aa`, 2026-12-18, "Merge pull request #254 from omnipha/feat/cpboot-252" |
| "v103" commit | `4e96a5b7b1aa420a649e68da7472698141fc5875`, 2026-12-17: fetchable (fetched with `--depth 1`; checkout stays on HEAD) |
| Upstream | git.kernel.org torvalds/linux tag v7.3, `c03c1a14507dfaf8b856c2608f9ac216021fc222` (tag signature not verified) |
| omnipha Makefile | 7.3.0, empty EXTRAVERSION |
| Trees | `/home/<user>/Documents/s21Ultra/src/{omnipha-linux,mainline-v7.3}` |
| Patch | `/home/<user>/Documents/s21Ultra/src/omnipha-vs-v7.3.patch`, sha256 `7051652fed0637c6d89ea5d688154dd723e435c95a512fb2d9cd8e8aa91b9c33` |

The patch has 287 of the 288 changed paths. `diff` cannot represent the added symlink `p3s-rescue/scripts/make-guard-bin/make -> ../p3s-make-guard` (and returned rc=2 on it).

## Size of the delta (git tree comparison: blob and mode)
206 added, 82 modified, 0 deleted. No mode changes on existing files. 78,599 lines added, 420 removed.

| Top level | Added | Modified | Lines added |
|---|---:|---:|---:|
| p3s-rescue | 169 | 0 | ~57,240 |
| drivers | 11 | 65 | ~14,310 |
| arch | 5 | 8 | ~3,060 |
| docs | 8 | 0 | ~2,420 |
| include | 2 | 3 | ~450 |
| Documentation | 5 | 1 | ~450 |
| .github | 3 | 0 | ~260 |
| sound | 1 | 2 | ~220 |
| root (AGENTS.md, README.md) | 2 | 0 | ~170 |
| fs | 0 | 2 | 20 |
| init | 0 | 1 | 13 |

The full path list is in the appendix. (`diff -rq` prints only 109 lines because whole new directories collapse to one line.)

## Plain-build notes (functional, not safety)
- `arch/arm64/configs/p3s_rescue_defconfig`: `CONFIG_INITRAMFS_FORCE=y` (:29), no `INITRAMFS_SOURCE`, `CMDLINE_FORCE=y` (:35), `BUILTIN_DTB_FORCE=y` (:39), `ARM64_TEXT_OFFSET=0x80000` (:32), `P3S_DIAG=y` (:33). A plain build therefore yields an Image **without** the rescue userspace; `build.sh` adds that in a second pass.
- No `EXTRA_FIRMWARE`, signing-key or out-of-tree path options in either config.

## Flags (none reached by plain `make`)
### Build host: do not run these without reading them
- `p3s-rescue/scripts/build-rootfs.sh:66` requires passwordless sudo (`sudo -n`), then loop-mounts, chroots, bind-mounts `/dev` (:297-299) and runs `sudo -n rm -rf` on its mount dir. A wrong environment variable here can damage the host.
- `build-rootfs.sh:41` with `p3s-resolve-authkeys.sh:20-23` reads `~/.ssh/authorized_keys` or `~/.ssh/id_ed25519.pub` (public keys) and installs it for root and `rescue` in the image (:216-219). The image has passwordless sudo and an empty `rescue` password (`passwd -d`, :205).
- `build-rootfs.sh:1557` runs an arm64 `dropbearkey` under `sudo -n qemu-aarch64`.
- `p3s-rescue/scripts/apply-network.sh:33-37` uses your **private** key `~/.ssh/id_ed25519` to ssh to `root@198.51.100.2` (`P3S_HOST`).
- `p3s-rescue/scripts/install-omnipha-sync-timer.sh` with `p3s-rescue/systemd/*`: installs a **persistent user systemd timer** (every 15 min, `%h/github_repos/...` path) that fetches `omnipha/{deck,keel,rudder}` origin/main, builds and deploys (`build-omnipha-debs.sh:166,354`). Auto-deploy is gated by `~/.config/sprintcx/omnipha-sync.enabled`. This is a remote-code update channel into the build chroot and the phone. Do not install.
- `AGENTS.md:63` and `p3s-rescue/README.md:21` ask agent sessions to put `make-guard-bin` first in `PATH`, including in `~/.bashrc`/`~/.profile`; `p3s-make-guard:13` suggests linking it as `~/.local/bin/make`. I read the shim: it only refuses certain `-C ... M=` calls and otherwise execs the real make; no network or writes. It still replaces `make` with repo-controlled code, so do not enable it.
- `p3s-rescue/scripts/package-bootimg.sh:71` `eval`s the output of an inline Python parser of a stock boot.img (strings are `shlex.quote`d); `:25` writes a hand-off bundle outside the repo (`<data-root>/mb011/images`); `:118` signs with `P3S_AVB_KEY` if set.
- `verify-rootfs.sh` (named in `AGENTS.md:76`) uses `sudo -n` throughout: loop mount (:170), `rm -rf` of its mount dir (:163), `chmod` over dumped files (:177), and runs a `dropbearkey` as root, via qemu on x86-64 (:273-275).
- `build-omnipha-debs.sh` (run by the sync timer) runs generated scripts with `sudo -n` (:357, :389) and copies into a chroot as root (:305). `test-omnipha-headless-e2e.sh:110-126` uses sudo mounts and `rm -rf`.
- `build.sh:18` writes to `/tmp/p3s-out` by default (predictable shared path) and `build.sh:147` runs `rm -rf` on `<outdir>/work`.
- Scripts that mention `ssh`/`scp` and act on a remote device include `apply-network.sh`, `deploy-rootfs.sh`, `measure*.sh`, `p3s-omnipha-sync-service.sh`, several `p3s-*-accept/diag` probes and `test-*` files.
- Hard-coded foreign home paths as defaults: `build.sh:25,27,30,53` (`/home/<user>/...`), `p3s-data-root.sh` (`/home/<user>/phone-second-life-data`).
- `build.sh:199-205` runs `./configure` and `make` inside the Dropbear tarball (hash pinned).

### Agent-directed text (treated as data, not followed)
- `AGENTS.md:9-13`: pull main, change, "Measure on the device. Only the `boot` partition is written", update STATUS.md, record evidence as an issue comment.
- `AGENTS.md:57-61`: "Always build out-of-tree modules with `p3s-rescue/scripts/p3s-oot-module-build.sh`" (gives the command).
- `AGENTS.md:63`: the `PATH` guard above. `AGENTS.md:76`: keep `verify.sh`, `verify-rootfs.sh` and `test-*.sh` passing (that asks an agent to run repo scripts).
- `README.md:61`: "Install a coding agent, clone this repository on the device, investigate what is missing and contribute the fix".
- Nothing found that asks for credentials, hidden actions or exfiltration. Note for our agents: cloning into a directory and working there may auto-load `AGENTS.md`.

### CI (`.github/workflows/`, runs only on GitHub)
`host-tests.yml:29-30`, `kernel-build.yml:30-31`, `workflow-lint.yml:30-31`: `sudo apt-get` installs. `permissions: contents: read`. `actions/checkout@v4` only. No secrets used.

### Binaries, blobs, obfuscation
- Added or modified binary files: **none** (checked with `file --mime-encoding` on all 288 paths except the symlink).
- No embedded base64 runs of 65+ characters (path-like and separator lines excluded), no `\x` escape chains, no `#embed`, no bidi/zero-width characters, no private-key or common token patterns in added lines.
- Decoder/eval hits: `p3s-omnipha-accept.sh` base64-decodes a PNG screenshot and writes it (header checked, not executed); `avbtool` uses `bytes.fromhex` on a key; other `eval`s are in shell scripts (indirect variables, stock boot.img parsing, remote argument splitting, test stubs). None executes an embedded blob.
- `p3s-rescue/tools/avbtool`: vendored Python script, 241,912 bytes, sha256 `1aa6f2b462aa67aa3fdf488bee83ab517de8ad9d8228c7b45c35267ab2cf6781`. Uses `subprocess` (openssl, signing helpers). **Not compared with AOSP** and not fully read; use a distro `avbtool` (`P3S_AVBTOOL`) instead.
- Proprietary BCM4389 Wi-Fi/BT firmware is not in the tree; `p3s-rescue/firmware/README.md` says to extract it from stock `vendor.img` into the git-ignored `firmware/p3s/`.

### Coverage limit
`build.sh`, `p3s-make-guard`, `AGENTS.md`, README and workflows were read (build.sh with comments and some lines filtered). `build-rootfs.sh`, `package-bootimg.sh` and the other roughly 125 scripts were only grep-reviewed for network, sudo, SSH/token, eval and encoding patterns, with hits partly inspected. The `test-*.sh`, `deploy-*.sh` (ssh + remote sudo on the phone) and probe/accept scripts were not read individually.

## Pinned external inputs (read as text)
### `build.sh`
No download URLs and no network commands: you supply local files via `P3S_*` variables; all are checked with `sha256sum -c`. Dropbear and BusyBox hashes are fixed; the APK hashes can be overridden by `P3S_*_SHA256`.

| Input | SHA-256 |
|---|---|
| dropbear-2026.94.tar.bz2 | `e098034a843699200c8c977a991fff73159735bf795d5f72ef672c41a6b1ae81` |
| busybox-static_1.37.0-7ubuntu1_arm64.deb | `fcf50794faf920455895d7ef103d1c54b9ebf7f18d2e52982dbf3903b7769592` |
| sudo-rs-0.2.15-r0 apk | `2d8dcc3726c5401b6ec28b8632aa038810452c48df9966d067c0fc27e9ff2698` |
| musl-1.2.6-r5 | `d59b8eecf8bd212162171bd816861c19319a5616e33380ae68fa9fcb7d2f4d1b` |
| linux-pam-1.7.1-r4 | `ca2f422ac08d0b06496900b93e24d83294fa8ae523abafca7cac24b90e1234b8` |
| libgcc-15.2.0-r9 | `23653103b2adf85dab73e4e35047f64b8671cd654e2d0291f44bec549084afd1` |
| e2fsprogs-1.47.4-r0 | `7071d075262b1fdd3996e86c7955f219e00ce55e0774e54a62566c2bd11c493f` |
| e2fsprogs-libs-1.47.4-r0 | `476555b7a8178a8acf7cd94e0b3d10deb12ac236b9e78e04fc1648f0a29e3ea5` |
| libcom_err-1.47.4-r0 | `b8d23585a851bfc732cfb39638b5d92c88a309ba1eb52243796c69c18a978b10` |
| libblkid-2.42.4-r3 | `0a01844c07c3ae1ba0388a83316466ef2b41c6ccd46efff19bbcfdfbcaac78a5` |
| libuuid-2.42.4-r3 | `61844afc7b573f6b21cb6c644ba485ea1597c9969219b5ad8c8e9f5f0dc2590b` |
| libeconf-0.8.4-r0 | `dd863710179743e49a6f2d446576aec31dbc5ab61f88da254e054f530b99cdb1` |
| iw-6.17-r0 | `28b12964ec10553bb853cc93fea0b6add20b29fb11573ee4e44e1392837241ce` |
| libnl3-3.12.0-r0 | `462da328a92f1f5bd9089b8055e542afba3d91015a820191e36ad3a1fb2011a9` |

Also needs: aarch64-linux-gnu-gcc and strip (hard-coded GCC cross toolchain, not LLVM), dtc, dpkg-deb, depmod, modinfo; optional SSH key (`P3S_AUTHORIZED_KEYS`) and WLAN/BT firmware.

### `build-rootfs.sh`
- Downloads Debian `trixie` arm64 with `mmdebstrap` from `http://deb.debian.org/debian` (:34-35, :150-155; apt signature checks, **no pinned hashes**), then `apt-get update/install` in the chroot (:301-302).
- Package list includes `firmware-brcm80211` from Debian `non-free-firmware`.
- Requires mmdebstrap, truncate, mkfs.ext4, e2fsck, e2label (:56), qemu-aarch64 on x86-64 (:58), passwordless sudo, operator SSH key, and by default locally built Omnipha `.deb`s; optional Mesa `.deb`, firmware, NetworkManager file.

### `package-bootimg.sh`
No downloads. Requires `mkbootimg`, `python3`, `avbtool` (env, then PATH, then vendored), a built Image, DTB and initramfs; optional stock `boot.img` (`P3S_STOCK_BOOT`) and `P3S_AVB_KEY`.

### `mesa/build-mesa-g78-deb.sh` (for completeness)
`curl` from `https://deb.debian.org/debian/pool/main/m/mesa/`: `mesa_25.0.7.orig.tar.xz` sha256 `592272df3cf01e85e7db300c449df5061092574d099da275d19e97ef0510f8a6`; `mesa_25.0.7-2+deb13u1.debian.tar.xz` sha256 `7ea51db6f4c6a39d28269975b7f652e37333a283819557c5901cbd3eccee446a`. URLs can be overridden; hashes are checked.

## Device-relevant delta
- **Defconfig:** `arch/arm64/configs/p3s_rescue_defconfig` (180 lines); fragment `arch/arm64/configs/p3s_audio_speaker.config`.
- **DT:** `arch/arm64/boot/dts/exynos/exynos2100-p3s.dts` (899 lines), `exynos2100.dtsi` (1533), dtb added in that directory's `Makefile`; `include/dt-bindings/clock/samsung,exynos2100-cmu.h`.
- **New drivers:**
  - `drivers/clk/samsung/clk-exynos2100.c`
  - `drivers/iio/light/tsl2510.c`
  - `drivers/input/keyboard/s2mps23_acpm_key.c`
  - `drivers/net/wireless/broadcom/brcm80211/brcmfmac/s2mpu.{c,h}`
  - `drivers/regulator/s2mps2x-acpm-regulator.c`
  - `drivers/rtc/rtc-s2mps23-acpm.c`
  - `drivers/soc/samsung/exynos-cpboot.c` (modem)
  - `drivers/thermal/samsung/exynos_acpm_tmu.c`
  - `drivers/usb/typec/max77705_typec.c`
  - `drivers/video/backlight/exynos_dsim_bl.c`
  - `sound/soc/samsung/p3s_cs35l40.c`
  - `arch/arm64/kernel/p3s_diag_bands.c`, `include/linux/p3s_diag.h`
- **Out-of-tree diagnostic modules:** `p3s-rescue/modules/{p3s_abox_probe,p3s_calliope_spike}/`.
- **Mesa:** `p3s-rescue/mesa/mesa-25.0.7-panfrost-add-Mali-G78.patch` (small; only `src/panfrost/lib/pan_props.c`).
- **Core changes to review before flashing (not audited):** `arch/arm64/kernel/{head.S,setup.c,pi/map_kernel.c,pi/map_range.c}`, `init/main.c`, `drivers/scsi/sd.c`, `drivers/ufs/core/ufshcd.c`, `drivers/ufs/host/ufs-exynos.c`, PCIe/PHY/pinctrl/pmdomain changes, `drivers/of/property.c`, `fs/pstore/ram.c`.

## Appendix: all changed paths

### Added

**.github**
- `.github/workflows/host-tests.yml`
- `.github/workflows/kernel-build.yml`
- `.github/workflows/workflow-lint.yml`

**(root)**
- `AGENTS.md`
- `README.md`

**Documentation**
- `Documentation/devicetree/bindings/sound/samsung,exynos2100-abox-uaif.yaml`
- `Documentation/devicetree/bindings/sound/samsung,exynos2100-p3s-audio.yaml`
- `Documentation/p3s/STATUS.md`
- `Documentation/p3s/poweroff-244-test-procedure.md`
- `Documentation/p3s/status-details.md`

**arch**
- `arch/arm64/boot/dts/exynos/exynos2100-p3s.dts`
- `arch/arm64/boot/dts/exynos/exynos2100.dtsi`
- `arch/arm64/configs/p3s_audio_speaker.config`
- `arch/arm64/configs/p3s_rescue_defconfig`
- `arch/arm64/kernel/p3s_diag_bands.c`

**docs**
- `docs/.gitignore`
- `docs/brcmfmac-bcm4389-skip-p2pdev.patch`
- `docs/p3s-abox-audio-audit.md`
- `docs/p3s-acceptance-matrix.md`
- `docs/p3s-brcmfmac-p2p-analysis.md`
- `docs/p3s-clk-pd-audit.md`
- `docs/p3s-display-blank-129.md`
- `docs/p3s-gpu-headless-wayland.md`

**drivers**
- `drivers/clk/samsung/clk-exynos2100.c`
- `drivers/iio/light/tsl2510.c`
- `drivers/input/keyboard/s2mps23_acpm_key.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/s2mpu.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/s2mpu.h`
- `drivers/regulator/s2mps2x-acpm-regulator.c`
- `drivers/rtc/rtc-s2mps23-acpm.c`
- `drivers/soc/samsung/exynos-cpboot.c`
- `drivers/thermal/samsung/exynos_acpm_tmu.c`
- `drivers/usb/typec/max77705_typec.c`
- `drivers/video/backlight/exynos_dsim_bl.c`

**include**
- `include/dt-bindings/clock/samsung,exynos2100-cmu.h`
- `include/linux/p3s_diag.h`

**p3s-rescue**
- `p3s-rescue/README.md`
- `p3s-rescue/ci/RESULT.txt.fixture`
- `p3s-rescue/docs/boot-failure-triage.md`
- `p3s-rescue/docs/owner-139-wake-check.md`
- `p3s-rescue/dropbear/localoptions.h`
- `p3s-rescue/firmware/.gitignore`
- `p3s-rescue/firmware/README.md`
- `p3s-rescue/initramfs/etc/e2fsck.conf`
- `p3s-rescue/initramfs/etc/group`
- `p3s-rescue/initramfs/etc/issue`
- `p3s-rescue/initramfs/etc/pam.d/sudo`
- `p3s-rescue/initramfs/etc/passwd`
- `p3s-rescue/initramfs/etc/rescue.conf`
- `p3s-rescue/initramfs/etc/shells`
- `p3s-rescue/initramfs/etc/sudoers`
- `p3s-rescue/initramfs/etc/sudoers.d/90-rescue`
- `p3s-rescue/initramfs/etc/systemd/network/10-gadget.link`
- `p3s-rescue/initramfs/init`
- `p3s-rescue/initramfs/usr/bin/rescue-menu`
- `p3s-rescue/initramfs/usr/bin/rescue-telnet`
- `p3s-rescue/initramfs/usr/lib/p3s-gadget.sh`
- `p3s-rescue/initramfs/usr/lib/p3s-gpu.sh`
- `p3s-rescue/initramfs/usr/lib/p3s-pcie.sh`
- `p3s-rescue/initramfs/usr/sbin/p3s-blockmap`
- `p3s-rescue/initramfs/usr/sbin/p3s-find-userdata`
- `p3s-rescue/initramfs/usr/sbin/p3s-flash-boot`
- `p3s-rescue/initramfs/usr/sbin/p3s-flash-rootfs`
- `p3s-rescue/initramfs/usr/sbin/p3s-gadget-init`
- `p3s-rescue/initramfs/usr/sbin/p3s-go-rootfs`
- `p3s-rescue/initramfs/usr/sbin/p3s-gpu-init`
- `p3s-rescue/initramfs/usr/sbin/p3s-pcie-init`
- `p3s-rescue/initramfs/usr/sbin/p3s-reboot-recovery`
- `p3s-rescue/initramfs/usr/sbin/p3s-touch-probe`
- `p3s-rescue/initramfs/usr/sbin/p3s-touch-selftest`
- `p3s-rescue/initramfs/usr/sbin/p3s-ufs-stress`
- `p3s-rescue/mesa/.gitignore`
- `p3s-rescue/mesa/README.md`
- `p3s-rescue/mesa/build-mesa-g78-deb.sh`
- `p3s-rescue/mesa/mesa-25.0.7-panfrost-add-Mali-G78.patch`
- `p3s-rescue/modules/p3s_abox_probe/Makefile`
- `p3s-rescue/modules/p3s_abox_probe/p3s_abox_probe.c`
- `p3s-rescue/modules/p3s_abox_probe/p3s_el2_log.h`
- `p3s-rescue/modules/p3s_calliope_spike/Makefile`
- `p3s-rescue/modules/p3s_calliope_spike/p3s_calliope_gate.h`
- `p3s-rescue/modules/p3s_calliope_spike/p3s_calliope_spike.c`
- `p3s-rescue/scripts/apply-network.sh`
- `p3s-rescue/scripts/build-omnipha-debs.sh`
- `p3s-rescue/scripts/build-rootfs.sh`
- `p3s-rescue/scripts/build.sh`
- `p3s-rescue/scripts/deploy-omnipha-debs.sh`
- `p3s-rescue/scripts/deploy-omnipha.sh`
- `p3s-rescue/scripts/deploy-rootfs.sh`
- `p3s-rescue/scripts/flash-boot.sh`
- `p3s-rescue/scripts/install-omnipha-sync-timer.sh`
- `p3s-rescue/scripts/make-guard-bin/make`
- `p3s-rescue/scripts/measure-clk-pd.sh`
- `p3s-rescue/scripts/measure-twrp.sh`
- `p3s-rescue/scripts/measure.sh`
- `p3s-rescue/scripts/p3s-abox-probe.sh`
- `p3s-rescue/scripts/p3s-acceptance.sh`
- `p3s-rescue/scripts/p3s-acpm-audio-status.sh`
- `p3s-rescue/scripts/p3s-amp-status.sh`
- `p3s-rescue/scripts/p3s-apps-setup.sh`
- `p3s-rescue/scripts/p3s-audio-accept.sh`
- `p3s-rescue/scripts/p3s-blank-cycles.sh`
- `p3s-rescue/scripts/p3s-blank-diag.sh`
- `p3s-rescue/scripts/p3s-bt-a2dp-autoconnect.service`
- `p3s-rescue/scripts/p3s-bt-a2dp-autoconnect.sh`
- `p3s-rescue/scripts/p3s-bt-audio-status.sh`
- `p3s-rescue/scripts/p3s-calliope-spike.sh`
- `p3s-rescue/scripts/p3s-data-root.sh`
- `p3s-rescue/scripts/p3s-gpu-accept.sh`
- `p3s-rescue/scripts/p3s-harx-inspect.py`
- `p3s-rescue/scripts/p3s-make-guard`
- `p3s-rescue/scripts/p3s-omnipha-accept.sh`
- `p3s-rescue/scripts/p3s-omnipha-sync-service.sh`
- `p3s-rescue/scripts/p3s-omnipha-sync.sh`
- `p3s-rescue/scripts/p3s-oot-module-build.sh`
- `p3s-rescue/scripts/p3s-panel-accept.sh`
- `p3s-rescue/scripts/p3s-phosh-session`
- `p3s-rescue/scripts/p3s-pwrkey-latency.sh`
- `p3s-rescue/scripts/p3s-resolve-authkeys.sh`
- `p3s-rescue/scripts/p3s-touch-accept.sh`
- `p3s-rescue/scripts/p3s-usb-audio-status.sh`
- `p3s-rescue/scripts/p3s-wlan-accept.sh`
- `p3s-rescue/scripts/p3s-wlan-try.sh`
- `p3s-rescue/scripts/package-bootimg.sh`
- `p3s-rescue/scripts/reference/measure-clk-pd-v54.txt`
- `p3s-rescue/scripts/test-abox-el2-log.sh`
- `p3s-rescue/scripts/test-abox-probe.sh`
- `p3s-rescue/scripts/test-acceptance.sh`
- `p3s-rescue/scripts/test-acpm-audio-status.sh`
- `p3s-rescue/scripts/test-amp-status.sh`
- `p3s-rescue/scripts/test-apps-setup.sh`
- `p3s-rescue/scripts/test-audio-accept.sh`
- `p3s-rescue/scripts/test-audio-sink-audit.sh`
- `p3s-rescue/scripts/test-backlight-hbm-audit.sh`
- `p3s-rescue/scripts/test-blank-cycles.sh`
- `p3s-rescue/scripts/test-blank-diag.sh`
- `p3s-rescue/scripts/test-bt-audio-status.sh`
- `p3s-rescue/scripts/test-bt-pairing-audit.sh`
- `p3s-rescue/scripts/test-build-omnipha-debs.sh`
- `p3s-rescue/scripts/test-calliope-spike-gate.sh`
- `p3s-rescue/scripts/test-calliope-spike.sh`
- `p3s-rescue/scripts/test-camera-audit.sh`
- `p3s-rescue/scripts/test-ci-coverage.sh`
- `p3s-rescue/scripts/test-cold-boot-audit.sh`
- `p3s-rescue/scripts/test-cpboot.sh`
- `p3s-rescue/scripts/test-cpufreq-audit.sh`
- `p3s-rescue/scripts/test-data-root.sh`
- `p3s-rescue/scripts/test-deploy-omnipha-debs.sh`
- `p3s-rescue/scripts/test-deploy-omnipha.sh`
- `p3s-rescue/scripts/test-display-audit.sh`
- `p3s-rescue/scripts/test-docs-consistency-audit.sh`
- `p3s-rescue/scripts/test-docs-consistency.sh`
- `p3s-rescue/scripts/test-dropbear-emergency.sh`
- `p3s-rescue/scripts/test-exynos-acpm-tmu.sh`
- `p3s-rescue/scripts/test-exynos-dsim-bl.sh`
- `p3s-rescue/scripts/test-fingerprint-audit.sh`
- `p3s-rescue/scripts/test-flash-boot.sh`
- `p3s-rescue/scripts/test-gps-nfc-audit.sh`
- `p3s-rescue/scripts/test-gpu-accept.sh`
- `p3s-rescue/scripts/test-gpu-init.sh`
- `p3s-rescue/scripts/test-gpu-row-audit.sh`
- `p3s-rescue/scripts/test-haptic-audit.sh`
- `p3s-rescue/scripts/test-harx-inspect.sh`
- `p3s-rescue/scripts/test-light-calib-audit.sh`
- `p3s-rescue/scripts/test-make-guard.sh`
- `p3s-rescue/scripts/test-modem-audit.sh`
- `p3s-rescue/scripts/test-omnipha-accept.sh`
- `p3s-rescue/scripts/test-omnipha-headless-e2e.sh`
- `p3s-rescue/scripts/test-omnipha-sync-timer.sh`
- `p3s-rescue/scripts/test-oot-module-build.sh`
- `p3s-rescue/scripts/test-p3s-omnipha-sync.sh`
- `p3s-rescue/scripts/test-package-bootimg.sh`
- `p3s-rescue/scripts/test-packaged-bootimg-self.sh`
- `p3s-rescue/scripts/test-packaged-bootimg.sh`
- `p3s-rescue/scripts/test-panel-accept.sh`
- `p3s-rescue/scripts/test-pcie-init.sh`
- `p3s-rescue/scripts/test-phosh-check.sh`
- `p3s-rescue/scripts/test-pwrkey-latency.sh`
- `p3s-rescue/scripts/test-rootfs-drift.sh`
- `p3s-rescue/scripts/test-rootfs-systemd-units.sh`
- `p3s-rescue/scripts/test-s2mps23-rtc.sh`
- `p3s-rescue/scripts/test-s2mps2x-sys-off.sh`
- `p3s-rescue/scripts/test-simpledrm-panel.sh`
- `p3s-rescue/scripts/test-thermal-cooling.sh`
- `p3s-rescue/scripts/test-touch-accept.sh`
- `p3s-rescue/scripts/test-touch-selftest.sh`
- `p3s-rescue/scripts/test-ufs-rw.sh`
- `p3s-rescue/scripts/test-unplugged-audit.sh`
- `p3s-rescue/scripts/test-usb-audio-status.sh`
- `p3s-rescue/scripts/test-usb-role-audit.sh`
- `p3s-rescue/scripts/test-verify-sound-guard.sh`
- `p3s-rescue/scripts/test-volume-keys-audit.sh`
- `p3s-rescue/scripts/test-wake-log.sh`
- `p3s-rescue/scripts/test-wake-soak-v101-audit.sh`
- `p3s-rescue/scripts/test-wlan-accept.sh`
- `p3s-rescue/scripts/test-wlan-fw-audit.sh`
- `p3s-rescue/scripts/test-wlan-regdom.sh`
- `p3s-rescue/scripts/test-wlan-try.sh`
- `p3s-rescue/scripts/test-workflow-lint.sh`
- `p3s-rescue/scripts/verify-rootfs.sh`
- `p3s-rescue/scripts/verify.sh`
- `p3s-rescue/src/p3s-reboot-mode.c`
- `p3s-rescue/src/rescue-menu-keys.c`
- `p3s-rescue/systemd/p3s-omnipha-sync.service`
- `p3s-rescue/systemd/p3s-omnipha-sync.timer`
- `p3s-rescue/tools/avbtool`

**sound**
- `sound/soc/samsung/p3s_cs35l40.c`

### Modified

**Documentation**
- `Documentation/devicetree/bindings/power/pd-samsung.yaml`

**arch**
- `arch/arm64/Kconfig`
- `arch/arm64/boot/dts/exynos/Makefile`
- `arch/arm64/include/asm/kernel-pgtable.h`
- `arch/arm64/kernel/Makefile`
- `arch/arm64/kernel/head.S`
- `arch/arm64/kernel/pi/map_kernel.c`
- `arch/arm64/kernel/pi/map_range.c`
- `arch/arm64/kernel/setup.c`

**drivers**
- `drivers/clk/samsung/Makefile`
- `drivers/firmware/samsung/exynos-acpm.c`
- `drivers/gpu/drm/panfrost/panfrost_device.c`
- `drivers/gpu/drm/panfrost/panfrost_device.h`
- `drivers/gpu/drm/panfrost/panfrost_drv.c`
- `drivers/gpu/drm/panfrost/panfrost_features.h`
- `drivers/gpu/drm/panfrost/panfrost_gpu.c`
- `drivers/gpu/drm/panfrost/panfrost_issues.h`
- `drivers/gpu/drm/panfrost/panfrost_mmu.c`
- `drivers/gpu/drm/sysfb/simpledrm.c`
- `drivers/iio/light/Kconfig`
- `drivers/iio/light/Makefile`
- `drivers/input/keyboard/Kconfig`
- `drivers/input/keyboard/Makefile`
- `drivers/input/touchscreen/s6sy761.c`
- `drivers/mfd/Kconfig`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/Makefile`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/bus.h`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/chip.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/commonring.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/commonring.h`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/core.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/core.h`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/feature.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/feature.h`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/fwil_types.h`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/p2p.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c`
- `drivers/net/wireless/broadcom/brcm80211/brcmutil/d11.c`
- `drivers/net/wireless/broadcom/brcm80211/include/brcm_hw_ids.h`
- `drivers/net/wireless/broadcom/brcm80211/include/brcmu_d11.h`
- `drivers/of/property.c`
- `drivers/pci/controller/dwc/pci-exynos.c`
- `drivers/pci/controller/dwc/pcie-designware-host.c`
- `drivers/pci/controller/dwc/pcie-designware.h`
- `drivers/phy/samsung/phy-exynos5-usbdrd.c`
- `drivers/phy/samsung/phy-gs101-ufs.c`
- `drivers/phy/samsung/phy-samsung-ufs.c`
- `drivers/phy/samsung/phy-samsung-ufs.h`
- `drivers/pinctrl/samsung/pinctrl-exynos-arm64.c`
- `drivers/pinctrl/samsung/pinctrl-exynos.c`
- `drivers/pinctrl/samsung/pinctrl-samsung.c`
- `drivers/pinctrl/samsung/pinctrl-samsung.h`
- `drivers/pmdomain/samsung/exynos-pm-domains.c`
- `drivers/power/supply/max17042_battery.c`
- `drivers/power/supply/max77705_charger.c`
- `drivers/regulator/Kconfig`
- `drivers/regulator/Makefile`
- `drivers/rtc/Kconfig`
- `drivers/rtc/Makefile`
- `drivers/scsi/sd.c`
- `drivers/soc/samsung/Kconfig`
- `drivers/soc/samsung/Makefile`
- `drivers/thermal/samsung/Kconfig`
- `drivers/thermal/samsung/Makefile`
- `drivers/ufs/core/ufshcd.c`
- `drivers/ufs/host/ufs-exynos.c`
- `drivers/usb/gadget/function/u_ether.c`
- `drivers/usb/gadget/udc/core.c`
- `drivers/usb/typec/Kconfig`
- `drivers/usb/typec/Makefile`
- `drivers/video/backlight/Kconfig`
- `drivers/video/backlight/Makefile`

**fs**
- `fs/pstore/Kconfig`
- `fs/pstore/ram.c`

**include**
- `include/linux/firmware/samsung/exynos-acpm-protocol.h`
- `include/linux/power/max77705_charger.h`
- `include/ufs/ufshcd.h`

**init**
- `init/main.c`

**sound**
- `sound/soc/samsung/Kconfig`
- `sound/soc/samsung/Makefile`
