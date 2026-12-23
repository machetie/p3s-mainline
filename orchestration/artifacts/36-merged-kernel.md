# 36. Merged kernel `merged-1` (watchdog + idle states + typec retry + CMA)

No phone contact. **Nothing here has been booted.** `dp/`, `keys/` and existing files in `out/` were not changed (`out/SHA256SUMS` appended only).

## Outputs
| File | sha256 |
|---|---|
| `out/boot-v103-merged1-hs.img` (high-speed only) | `ace80af3cbadce21b3c9b4e97e552a308edbf709fcff38982b0c764bd92ab00d` |
| `out/modules-v103-merged1.tar.xz` (22 modules) | `381a6d8ba1ca1143cec13005de7b1969f2fb7a7426ccc2699e8aebc0e3d21c30` |
| `out/extmods-merged1/p3s_dp.ko` (not in SHA256SUMS) | `833da4b59d540962323f6920a5edc0d419c069e24c387c70c7b7e26221e347a8` |
| `out/extmods-merged1/p3s_dpkms.ko` (not in SHA256SUMS) | `b1e90264d067cda49e522dfe31635fd61ec34bf3a6d24acc12a10379984324ca` |

## Contents
Branch `merged-1` (laptop and <build-host>, same hash `4a8ffe44b`), worktree `src/wt-merged`, on `extdisp` `3de0e3647`:
- `07bbe8afd` cherry-pick of `7e32a6ebe` (idle states, default off)
- `84e9bdbdd` cherry-pick of `fc7d69279` (typec debugfs `retry`)
- `4a8ffe44b` new: `linux,cma` node in `exynos2100-p3s.dts`

No conflicts (the two cherry-picks touch different files).

Build: <build-host> `build/v103-merged1-hs/build-merged.sh -hs exynos2100-p3s-hs`, derived from `build-idle.sh` (new source and build dirs, tarball name, CMA options and `cmacfg` check, `max77705_typec.dp_altmode=2` in `CMDLINE` and `wdcfg`). Log `build.log` next to it.

Deviation from `plans/build-host.md`: no full rsync (it would have overwritten <build-host> `dp/` while another worker edits it). `merged-1` was `git push`ed into <build-host>'s `src/omnipha-linux` and added with `git worktree add`; no repair needed.

## Config diff against `-wd-hs` (`scripts/diffconfig`)
```
-NTP_PPS n
 CMA n -> y
 CMDLINE "... softlockup_panic=1" -> "... softlockup_panic=1 max77705_typec.dp_altmode=2"
 CPU_IDLE_GOV_LADDER y -> n
 CPU_IDLE_GOV_MENU n -> y
 HZ_PERIODIC y -> n
 NO_HZ_IDLE n -> y
+CMA_ALIGNMENT 8
+CMA_AREAS 8
+CMA_DEBUGFS n
+CMA_SIZE_MBYTES 64
+CMA_SIZE_SEL_MAX n
+CMA_SIZE_SEL_MBYTES y
+CMA_SIZE_SEL_MIN n
+CMA_SIZE_SEL_PERCENTAGE n
+CMA_SYSFS n
+CONTIG_ALLOC y
+DMA_CMA y
+MEMORY_ISOLATION y
+NO_HZ_COMMON y
+TICK_ONESHOT y
```
(The `CMDLINE` line is shortened here; only the appended token differs.)

## `alloc_contig_pages`
Exported. `mm/page_alloc.c`: `EXPORT_SYMBOL(alloc_contig_pages_noprof);` (`alloc_contig_pages()` is a macro to it in `gfp.h`); also `EXPORT_SYMBOL(free_contig_range);`. Both are in the new `Module.symvers`. `CONTIG_ALLOC=y` comes from `CMA`.

**It does not use the 64 MiB CMA area.** `has_unmovable_pages()` in `mm/page_isolation.c` treats CMA pageblocks as unmovable unless the mode is `PB_ISOLATE_MODE_CMA_ALLOC`, and `alloc_contig_pages` does not use that mode (read from source, not run). To draw from CMA, a driver must use the DMA API (`dma_alloc_coherent`/`dma_alloc_wc`). `alloc_contig_pages` searches ordinary memory, can return memory above 4 GiB unless the gfp mask restricts the zone, and can fail on a fragmented system.

## CMA placement
- Automatic placement cannot overlap declared reservations (DT `reserved-memory` is scanned before `dma_contiguous_reserve()`). By my arithmetic, not run, it would be top-down below 4 GiB at about `0xf6000000-0xf9ffffff`, directly under the splash framebuffer (the gap above it, `0xfb194000-0xff000000`, is under 64 MiB). Artifacts 12/27/34 treat that upper area as unverified.
- So it is pinned: `size` 64 MiB, `alignment` 4 MiB, `alloc-ranges = <0x00 0xa0000000 0x10000000>`, `reusable`, `linux,cma-default`. memblock picks the block (normally the top, about `0xac000000`), so it cannot land on an existing reservation or the kernel/DTB.
- The window is inside DRAM bank `0x80000000-0xb8a00000`, below 4 GiB, and clear of every node in the p3s DTS: the highest one below it is `secure_camera` (ends `0x998b0000`), the next above is `el3mon` at `0xbff80000`; `ramoops` `0x8f000000` and the splash `0xfa000000-0xfb193fff` are far away.
- The stock base DTB (`stock/HZC2-XSA/vendor_boot.img`) declares no static region in the window, and places its own reusable heaps with `alloc-ranges` covering it (`vstream_heap`, `tui_heap`: `0x40000000` + `0xb0000000`). `dtbo` overlays and the live bootloader-patched FDT were **not** checked.
- Read in the source: the node passes `__rmem_cma_verify_node` (`reusable`, no `no-map`, no `cma=`) and the length checks in `__reserved_mem_alloc_size`. Not run.
- If the node's allocation ever failed, the kernel would fall back to the 64 MiB config default (automatic placement).

## Checks
| Check | Result |
|---|---|
| Build, `-hs` | `BUILD_OK`, `EMBED_OK`, `KO_UNCHANGED`, 0 lines matching word `warning`, `KREL=7.3.0-p3s-rescue+` |
| `CONFIG_OK`, `WD_CONFIG_OK`, `IDLE_CONFIG_OK`, `CMA_CONFIG_OK` | pass, both passes |
| Built `-hs` DTB (decompiled) | `linux,cma` node as above; 8 `cpu-idle-states`; `maximum-speed = "high-speed"`; DTB found byte for byte in `Image` |
| `strings Image` | command line ends `max77705_typec.dp_altmode=2`; `cpu-little-sleep` present |
| `System.map` | `max77705_typec_retry_write`, `__param_dp_altmode` |
| Modules | 22, all vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`; same file list as `-wd` |
| `unpack_bootimg` payload `cmp`; header diff against `-wd-hs` | pass; only kernel and ramdisk sizes differ |
| `avbtool verify_image` (as `boot.img`), algorithm NONE, size 67108864 | pass |
| Packed payloads and tarball sha256 = <build-host> build outputs | pass |
| `sha256sum -c SHA256SUMS`; old lines unchanged | 20 OK; pass |
| `p3s_dp`, `p3s_dpkms` with `W=1` | rc=0, 0 warnings. Built from a temporary copy of the laptop `dp/` sources (unchanged during the build), not in place; a snapshot of work in progress |

Packing: artifact 11's commands (header v3, os 11.0.0 / 2026-01, same `--cmdline`, AVB hash footer, NONE), on the laptop. The existing `scratchpad/pack` directory from an earlier worker was reused; only temporary files there were overwritten.

## Risks
Recovery from a bad boot needs the owner in download mode. None of these changes has been booted.
1. **CMA changes where DMA buffers come from.** Coherent allocations (UFS, USB gadget and others) now come from the CMA area around `0xac000000`. If firmware protects that range (S2MPU) or a device cannot reach it, storage or USB could fail, taking root and the rescue gadget with it. Stock's use of the window makes this unlikely; not proven. This is the newest and least tested change.
2. **Tickless idle and `psci_idle`**: idle states are off, but `NO_HZ_IDLE`, the `menu` governor, tick broadcast and the cpuidle driver are all new at run time. Do not enable a state (artifact 31: the PMU handshake is not ported).
3. **Lockup detectors panic and reboot** from boot (artifact 25). A hang introduced by 1 or 2 can loop reboots.
4. `dp_altmode=2` at boot skips the mode-1 "USB devices present" check, so DisplayPort entry is tried even with USB devices attached.
5. `merged-1` and the config exist only in these branches and the <build-host> script, not in a defconfig.
6. Modules have the same release string as older builds: an old `.ko` will load even though it was built for another config. Use only this tarball and `out/extmods-merged1/`.

## Install (for the lead; not run)
Keep the rollback pair ready first: `out/boot-v103-extdisp-wd-hs.img` and `out/modules-v103-extdisp-wd.tar.xz`, on the laptop and the phone. Make sure the owner can reach download mode.
1. Copy the image and tarball to the phone; check both with `sha256sum` against the table.
2. Save the current boot partition: `dd if=/dev/disk/by-partlabel/boot of=/root/boot-before-merged1.img bs=4M`.
3. Keep artifact 25 step 0 (`blacklist s3c2410_wdt`) unless the watchdog has already been tested.
4. Modules: `cp -a /usr/lib/modules/7.3.0-p3s-rescue+ /root/modules-before-merged1`, then `tar -C /usr -xf modules-v103-merged1.tar.xz` (paths are `lib/modules/...`; `-C /usr` keeps Arch's `/lib` symlink), copy any wanted `extmods-merged1/*.ko` to their usual place, `depmod -a 7.3.0-p3s-rescue+`.
5. `dd if=boot-v103-merged1-hs.img of=/dev/disk/by-partlabel/boot bs=4M conv=fsync`; verify with `head -c 67108864 /dev/disk/by-partlabel/boot | sha256sum` (the partition size is an assumed value, artifact 11); reboot.
6. First checks. CMA: `Reserved memory: created CMA memory pool at 0x...ac000000` (or another address in `0xa.......`) means the pin took; `cma: Reserved 64 MiB at ...` elsewhere means it was rejected and placed automatically: stop and report. Then `cat /proc/cmdline`; `dmesg | grep -iE 'cma|reserved mem|s2mpu|ufs.*err'`; `grep Cma /proc/meminfo` (expect `CmaTotal: 65536 kB`); `dmesg | grep altmode:`; `grep . /sys/devices/system/cpu/cpu1/cpuidle/state1/{name,disable,usage}` (disable 1, usage 0).

Rollback from a running system: `dd` the old image (or `/root/boot-before-merged1.img`) the same way, restore the old modules (below), reboot. If it does not boot: download mode (Vol Down + Power for 7 s forces a reset; artifact 06) and flash the old boot image.

**Flashing the old image does not restore the modules.** The root filesystem still holds the merged1 ones; they have the same release string but another config (CMA, tickless), so udev would load them into the old kernel. Restore right away, from the running system or the rescue initramfs shell (with root mounted, adjust the paths):
```
rm -rf /usr/lib/modules/7.3.0-p3s-rescue+
cp -a /root/modules-before-merged1 /usr/lib/modules/7.3.0-p3s-rescue+
depmod -a 7.3.0-p3s-rescue+
```
Then reboot.
