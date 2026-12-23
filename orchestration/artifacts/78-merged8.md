# 78. `merged8`: integration build, images `merged8a` and `merged8b`

2026-12-23. Built and packed only. Nothing was flashed or booted. Plan: `plans/merged8.md`, plus the orchestrator's
later addition (slice-5 `p3s_dpkms.ko`).

**Phone contact, against the task's rule:** by mistake the worker ran `ssh <user>@192.0.2.187 true 2>/dev/null </dev/null; true`
once, at the phone's address. Output and exit status were discarded, so whether it connected is unknown. No command
beyond `true` was sent. Nothing else touched either phone address.

## Outputs (appended to `out/SHA256SUMS`; `sha256sum -c` passes)
| File under `out/` | sha256 |
|---|---|
| `boot-v103-merged8a-hs.img` | `90c1b47541879b5ed11af9bfe63d6f3257ba5abed714eabc7554ede72331e0f5` |
| `boot-v103-merged8b-hs.img` | `bc1145c735397cc92f2c88bb7b7d756982d90d86bdf627e6fe6b48472c2c7dfd` |
| `modules-v103-merged8a.tar.xz` (24 modules) | `237797fe656ae1999674f13c3196d03b7e4f0ceec8ad631448348a0e29ff143a` |
| `modules-v103-merged8b.tar.xz` (24) | `c43fecebea52854bbf69b6307b656adcfb66d823d097d1a535f012901519d99a` |

`extmods-merged8a/` and `extmods-merged8b/` hold 13 byte-identical files each:

| Module | sha256 |
|---|---|
| `p3s_dp.ko` (= merged7a) | `fc481e2162b8e7523878d940b2ee5a690f83412080292a909cdeb62d943d7d5c` |
| `p3s_dpkms.ko` (default, = merged7a) | `9c8d2e5cddfd33910406ea256d1de3502e23305c2b48d72b1ea4e988820403e5` |
| `p3s_dpaudio.ko` (= merged7a) | `177981774302be42fa76e90d2b641c74d30d6d5b6858ef0d85a881cd2872b724` |
| `cs40l25.ko` (with today's bus fix) | `efb6e947a75e79eb326700744f72cd440f3cd9e6c543be3cf31447233105a98c` |
| `exynos2100-acpm-mif.ko` (= merged7a) | `edc48667cad4a656c92b61b94177f428526842b621461a2844a31fbbc2c535a0` |
| `p3s_clkpeek.ko` (= merged7a) | `e467b4b706115534f40a652524771817c26a408e86bd9da21cc92bc3f96598be` |
| `exynos2100-acpm-g3d.ko` | `ebc9e8ea94bea7bb503cc00a3432f3e7483a3d1ce79c2ed011fc901255c57e49` |
| `p3s_panel_probe.ko` (`panel-s3`) | `5c464c52781dbfaa68474238db6ab0f2c9b65d6bf4985318dfbb1f0e7963eb6a` |
| `nfc.ko` | `b77a019d41e12b397a5092b02add10eb799485e2b9491c3e6b8ad68af3f15adf` |
| `nci.ko` | `ca380d6f5459588f3aef8d8133361a3caab9ac47b57d9d97294b46190024229f` |
| `nxp-nci.ko` | `6e8595aecd2f0bd0a3c977f2e1e557cf3b73bda917a482373089fe65b220faf3` |
| `nxp-nci_i2c.ko` | `16643421f95734924235fc90ad0e0c41b4524cc2bd28c76d5dd1428b2b7c3b48` |
| `wacom_w9000.ko` | `50234fe0406468e617e949b6cbd63ba5fa80606dc957d20e08d8d14e1805608f` |

Extra, 8a only: `extmods-merged8a/slice5/p3s_dpkms.ko`
`a75a7072e7339a4625b9c69256697fe2d7180bbdf7b9fb2abacebcdffe5d8a6f` (live `dp/p3s_dpkms` with the `panel` parameter,
same `p3s_dp.ko`). Same module name as the default one: install only one.

## Source
Branch `merged8` from `689dd2807`, worktree `src/wt-merged8` (laptop and <build-host>). **8a = `93dc2e937`, 8b = `8dbe2c459`.**
Nothing pushed.

| Commit | Content | DTB `W=1` warnings (base 4) |
|---|---|---|
| `6ae08a52c`, `4c04a8e5a` | modem-fix 0001, 0002 | no DT change |
| `1630686eb`, `6a590a59f`, `89943bcc8` | charger 0001..0003 | no DT change |
| `b42be4b7e` | hall switch | 4 |
| `9f638aa82` | NFC | 4 |
| `3fd952c9b`, `f4fdb941d` | S Pen driver, DT | 4, 4 |
| `050c3bf49` | CMA 64 -> 192 MiB | 4 |
| `93dc2e937` | `display@19f00000` and `P3S_KMS_HELPERS` | 4 |
| `8dbe2c459` | PDMA0 / dp-audio (added lines equal `patches/dp-audio/0001` and the merged7 port), re-ported: `patches/merged8-ports/dp-audio-0001-on-merged8.patch` | 4 |

All other patches applied with plain `git apply --check`. (The plan says hall/NFC/S Pen were made on `67b3aa22f`;
artifact 75 says `689dd2807`.) In the display node, `clock-names` (`aclk-decon`, `pclk-decon`, `aclk-dma`, `aclk-dpp`,
`aclk-c2serv`, `pclk-dma`) and `power-domain-names` (`dpub`, `dpuf0`, `dpuf1`) are the worker's choice: the plan names
none, and slice 6 must use these. Interrupts are SPI 250 `frame-start`, 249 `frame-done`, as `panel-kms.md` says. The same
mapping is in the `panel-s3` probe source (`SPI_FRAME_START 250`, `SPI_FRAME_DONE 249`), which ran on the phone.

Source snapshot (sha256 prefixes): `p3s_dp.c 0265e722`, `p3s_dp.h 253b34ba`, `p3s_dpaudio.c d3fa646e`,
`backend_decon2.c eecd4631`, `backend_dummy.c eb639e2b`, `drv.c ebd170c6`, `edid.c 0dcc3e2a`, `p3s_dpkms.h 5ded344d`,
`p3s_panel_probe.c 1b6ca879`, `cs40l25.c 979c6678`, `exynos2100-acpm-g3d.c 5dc8a4ed`.
Slice-5 snapshot: only `drv.c` differs, `1e905746`. The slice-5 module was compiled with the worktree at `8dbe2c459`
against the 8a build dir; `93dc2e937..8dbe2c459` changes only the board DTS.

## Checks
| Check | Result |
|---|---|
| Both builds | rc 0; `BUILD_OK EMBED_OK KO_UNCHANGED`, all config checks incl. new `M8_CONFIG_OK`; kernel warnings 0 |
| External modules, `W=1` | 0 warnings (7 builds per image; slice5 too). NFC and wacom are in-tree builds |
| vermagic (37 = 13 external + 24 in tree, per image) | all `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` |
| `.gnu.linkonce.this_module` | 0x480 on all 37 and on slice5, same as merged7a |
| `-hs` DTB | CMA `size = <0xc000000>`, `display@19f00000`, `cover-switch`, `nfc@2b`, `digitizer@56`, `haptics@40`; `pl330`/`dp-audio` only in 8b; no `constant-charge-current-max-microamp` |
| Built-in DTB | each `-hs.dtb` occurs byte for byte in its `Image` |
| panel-kms build checks | `DRM_GEM_DMA_HELPER=y`; `drm_gem_dma_create` and `drm_fbdev_dma_driver_fbdev_probe` in `Module.symvers` |
| Modem fix | `6ae08a52c` is an ancestor of the built `HEAD`, tree clean; `fdt_scan_reserved_mem_late` is 0x358 bytes in 8a/8b `vmlinux`, 0x2f8 in 7a |
| slice5 module | `modinfo` shows `panel` (bool); `nm -u` shows `drm_gem_dma_dumb_create`, `drm_gem_dma_prime_import_sg_table`, `drm_fbdev_dma_driver_fbdev_probe`; the default module has no `gem_dma` reference |
| Packing | header v3, os 11.0.0 / 2026-01, same cmdline as merged7a; `avbtool verify_image` as `boot.img` pass, NONE; 67108864 bytes; kernel and ramdisk `cmp` equal |

Not run here: `checkpatch`, `dtbs_check`, any boot, and host tests (artifact 77 ran `test-cpboot.sh` on the modem
patches; not re-run).

## Config and module layout
8a and 8b `.config` are the same. Against merged7a: `NFC`, `NFC_NCI`, `NFC_NXP_NCI`, `NFC_NXP_NCI_I2C`,
`TOUCHSCREEN_WACOM_W9000` = `m`; `P3S_KMS_HELPERS`, `DRM_GEM_DMA_HELPER`, `FB_DMAMEM_HELPERS(_DEFERRED)` = `y`.
`Image` is 25805312 bytes (7a: 25739776).

**Module layout: no difference seen from merged7a.** Same vermagic and `this_module` size, and `p3s_dp`, `p3s_dpkms`,
`p3s_dpaudio`, `mif`, `clkpeek` came out byte-identical to the merged7a builds. In the two tarballs 23 of 24 in-tree
`.ko` are byte-identical; only `exynos-cpboot.ko` differs (modem-fix 0002). So the phone's merged7a modules should
load and work, except that the new `exynos-cpboot.ko` should replace the old one. MODVERSIONS is off, so still switch
image, module tree and external `.ko` together anyway. The slice-5 module needs a merged8 kernel (GEM DMA symbols).

## New at boot without a module load
1. **S Pen DT:** a new I2C controller (`usi_9`/`hsi2c_9`) probes, built in. Never exercised: a wrong gate can hang the
   boot. `wacom_avdd` (LDO20) is enabled at registration, expected off at late init; its voltage is not set.
2. **CMA 192 MiB:** expected at `0xa4000000`. Stop if it lands elsewhere, is smaller, or UFS/USB/S2MPU errors appear.
3. **Display node:** no driver binds. `DRM_GEM_DMA_HELPER` is built in. (Inference: an unbound consumer can delay the
   DPU power domains' `sync_state`.)
4. **Hall switch:** `gpio-keys` claims gpa3-6 with the volume keys; `SW_MACHINE_COVER`, no wakeup.
5. **NFC DT:** node `okay`, nothing binds without modules.
6. **Charger:** 0001 writes no current limit without the DT property; a failed float-voltage write now fails the probe.
   0002/0003 change `status`/`health` reporting.
7. **Modem, first full probe.** `exynos-cpboot` autoloads. On merged7a its probe oopsed partway (artifact 77), so
   unless the interim 0002 module was already loaded on 7a (not checked), this is its first complete run:
   `/dev/cp_rmem0`, `/dev/cp_rmem1`, the sysfs group (`cp_power` etc.) appear for the first time, and
   `p3s-modem.service`, if enabled, starts once `cp_power` exists. Do not casually read `cp_mbox` or `/dev/cp_rmem*`.
8. **8b only:** `dp-audio@1a510000`, PDMA0 node and fixed clock are created; PDMA0 is untouched until a module binds.

Suspend, haptics DT, thermal, BT and debug options are unchanged from merged7a.

## Autoload traps (`modinfo -F alias`)
| Module | Matches | If udev loads it |
|---|---|---|
| `cs40l25.ko` | `cirrus,cs40l25a` | Drives the haptics chip on `i2c@10550000` 0x40. Wanted (verified on the phone) |
| `nxp-nci_i2c.ko` (pulls `nxp-nci`, `nci`, `nfc`) | `nxp,nxp-nci-i2c` | Applies NFC pin states, takes IRQ gpa1-2 and ven/firm GPIOs. Unproven |
| `wacom_w9000.ko` | `wacom,w9020` | Talks to 0x56 on the new bus, holds `wacom_avdd`, takes the IRQ. Unproven |
| `exynos-cpboot.ko` (in tree) | `exynos-cpboot` DT node | `tray_detect` pin config, `vddrf` get (no enable), ioremaps, IRQs not enabled, creates the devices above. Rest of probe unproven |
| `p3s_dpaudio.ko` (8b) | `p3s,dp-audio` | Pulls in `p3s_dp`, touches PDMA0. Keep blacklisted |
| `nfc.ko` | `net-pf-39` | Loads on any `AF_NFC` socket, if installed |

`p3s_dp`, `p3s_dpkms`, `p3s_clkpeek`, `p3s_panel_probe`, `g3d`, `mif` have no alias. **NFC and wacom modules were
removed from staging before `depmod`**: they are in `extmods-*` only, not in the tarball or initramfs (which keep
empty `nfc` directories). `insmod` them by path. In-tree `of:` aliases are the same five as before (UFS x2, TRNG,
watchdog, `exynos-cpboot`). The initramfs `/init` only `insmod`s the UFS modules.

## Install and rollback (lead; not run)
The phone runs merged7a. Rollback set on laptop and phone first.
1. Verify sha256 on the phone; `dd if=/dev/disk/by-partlabel/boot of=/root/boot-before-merged8.img bs=4M`.
2. `cp -a /usr/lib/modules/7.3.0-p3s-rescue+ /root/modules-before-merged8`; save the installed external `.ko`
   files (`p3s_*`, `cs40l25`, `g3d`) and `/etc/modprobe.d/p3s-*.conf`.
3. `tar -C /usr -xf modules-v103-merged8a.tar.xz`; replace the external `.ko` files where they are installed (one
   `p3s_dpkms.ko` only).
4. **Haptics autoload:** merged7's runbook added `blacklist cs40l25` to `/etc/modprobe.d/p3s-merged7.conf`. Remove
   that line, keep `blacklist p3s_dpaudio`, and put the new `cs40l25.ko` under the module tree. Never install the NFC
   or wacom modules there. `depmod -a 7.3.0-p3s-rescue+`.
   Optional for the first boot: `echo 'blacklist exynos-cpboot' > /etc/modprobe.d/p3s-merged8-modem.conf` (and keep
   `p3s-modem.service` disabled), then load it by hand once the rest is checked.
5. `dd if=boot-v103-merged8a-hs.img of=/dev/disk/by-partlabel/boot bs=4M conv=fsync`; verify; reboot.
6. Checks: `dmesg | grep -iE 'cma|reserved mem|s2mpu|ufs|105e0000|ldo20|wacom_avdd|max77705|max170|cpboot'`;
   `grep CmaTotal /proc/meminfo` (196608 kB); USB gadget and storage; panel and DP; charger table in artifact 74;
   then hall, NFC and S Pen per artifact 75.
7. Slice 5, after 8a is good: swap in `slice5/p3s_dpkms.ko`, `depmod -a`; test `panel=0` first, then `panel=1`
   (`plans/panel-kms.md` slice 5).
8. 8b only after 8a is good: repeat 3 and 5 with the 8b files.

Rollback while the phone boots: restore the module directory, external `.ko` and modprobe files, `depmod -a`, `dd` the
saved boot image, reboot. If it does not boot: flash the old image from download mode, then reach it over USB and
restore the module files the same way. For a hang, see the hang-recovery note (the key combo has failed before).

## Skipped or not done
- `p3s_dpkms-pm.ko` not built (not in the plan). `patches/suspend/p3s_dpkms-pm.diff` no longer compiles against the
  slice-5 source (`struct p3s_dpkms` has no member `retry`; it is now `p->dp.retry`), as reported by the orchestrator,
  not checked here. Not fixed.
- No `drivers-oot/spen` exists. `constant-charge-current-max-microamp` not added.

## Left on <build-host> (under `s21Ultra/`)
`src/wt-merged8`, `build/v103-merged8{a,b}-hs`, `build/ext-merged8{a,b}`, `build/merged8-dtb`, `merged8-in/`,
`merged8-scripts/` (`all.sh`, `build.sh`, `gen.py`, `all.log`), `dp-merged8/`, `dp-merged8-slice5/`, `oot-merged8/`,
`out/`.
