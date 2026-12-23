# 25. Kernel with watchdog, lockup detectors and resized ramoops

No phone contact. **Nothing here has been booted.** Kernel source unchanged (`src/wt-extdisp` at `3de0e3647`), no DT change.

## Outputs (`out/`, appended to `out/SHA256SUMS`)
- `boot-v103-extdisp-wd.img` `fb1ea227ccc31f07bee0de96e095f6f915c005b404245f5cc9d8d1580d36d442`
- `boot-v103-extdisp-wd-hs.img` `430a91cb1fd0014424290bf5cbcadc2cde6f48e16d344c5eb0984744d7a73413`
- `modules-v103-extdisp-wd.tar.xz` `b98cdf8b0c1138270ce204885d3797fa9918e04978fb6a50ba8b30f9313e3d4b` (22 modules; new one is `s3c2410_wdt.ko`)

Install the tarball together with the image (same release string, different struct layouts). **Read "Test on the phone" step 0 first.**

## What changed
<build-host> `build/v103-extdisp-wd/build-wd.sh` (same copy in `-wd-hs/`) is artifact 20's `build.sh` with new build dirs, one added `scripts/config` line, a `wdcfg` check after both `olddefconfig` passes, and the new tarball name. A trial config is in `build/v103-extdisp-wd-cfg/`.

Config diff against the artifact 20 build:
- Requested, all present in both final `.config`s: `WATCHDOG`, `WATCHDOG_CORE`, `WATCHDOG_HANDLE_BOOT_ENABLED`, `WATCHDOG_SYSFS`, `LOCKUP_DETECTOR`, `SOFTLOCKUP_DETECTOR`, `HARDLOCKUP_DETECTOR`, `HARDLOCKUP_DETECTOR_BUDDY`, `BOOTPARAM_HARDLOCKUP_PANIC`, `DETECT_HUNG_TASK` = y; `S3C2410_WATCHDOG=m`; `WATCHDOG_NOWAYOUT` not set; `MAGIC_SYSRQ=y` (already was).
- `BOOTPARAM_SOFTLOCKUP_PANIC=1`, not `y`: it is an `int` in 7.3.
- `BOOTPARAM_HUNG_TASK_PANIC=0` (no panic on a hung task).
- Added, not in the plan: `DEBUG_KERNEL=y` (the detectors depend on it). `DEBUG_MISC` kept off.
- Came along: `DEBUG_INFO_NONE`, `RCU_TRACE`, `TRACE_CLOCK`, `DETECT_HUNG_TASK_BLOCKER` = y, `DEFAULT_HUNG_TASK_TIMEOUT=120`, `WATCHDOG_OPEN_TIMEOUT=0`.
- `HARDLOCKUP_DETECTOR_PREFER_BUDDY` not needed (no perf detector available, so buddy is used).
- Nothing requested was refused.

## Command line (`CONFIG_CMDLINE`, `CMDLINE_FORCE=y`; quoted with `strings` from both `Image`s)
```
console=ttyGS0 loglevel=8 ignore_loglevel panic=10 panic_on_oops=1 fbcon=font:TER16x32 console=tty0 printk.devkmsg=on ramoops.mem_address=0x8f000000 ramoops.mem_size=0x40000 ramoops.record_size=0x10000 ramoops.console_size=0x10000 ramoops.pmsg_size=0x10000 ramoops.ftrace_size=0 softlockup_panic=1
```
- **`ramoops.ftrace_size=0` is an addition to the plan.** `fs/pstore/ram.c` defaults it to 4096 (that is why the old error said 122880). Without it the dmesg area is 0x1F000, which holds one record, not two.
- Sum: console 0x10000 + pmsg 0x10000 + two records 0x20000 = 0x40000. This is from reading the source, not from a boot.
- The DT `ramoops@8f000000` node still has `record-size`/`pmsg-size` 0x20000. From the source, the command-line device probes first and the DT one then returns `-ENODEV`.
- DT `bootargs` and the mkbootimg `--cmdline` are unchanged.

## Device tree (decompiled with `dtc -I dtb -O dts` from both built DTBs; identical)
```
watchdog@10050000 {
        compatible = "samsung,exynos2100-wdt";
        reg = <0x10050000 0x100>;
        interrupts = <0x00 0x3ad 0x04>;
        clocks = <0x11>;                       /* fixed-clock "oscclk", 26 MHz */
        clock-names = "watchdog";
        samsung,syscon-phandle = <0x0c>;
        timeout-sec = <0x1e>;
};
system-controller@15860000 {
        compatible = "samsung,exynos2100-pmu", "syscon", "simple-mfd";
        reg = <0x15860000 0x10000>;
        phandle = <0x0c>;
```
No `status` property, so the node is enabled. `s3c2410_wdt.c` matches `samsung,exynos2100-wdt` (cluster 0 data). Each `Image` contains its own DTB. The driver gets the PMU with `syscon_regmap_lookup_by_phandle()` (line 793), so it uses the generic syscon (`MFD_SYSCON=y`) and does not depend on an `exynos-pmu` match. Probe was not run. Nothing needed changing.

## Checks
| Check | Result |
|---|---|
| Old build dirs mtimes unchanged | pass |
| Requested symbols in both `.config`s | pass (`WD_CONFIG_OK`; softlockup value is `1`) |
| Watchdog DT node, compatible, syscon | pass |
| Command line and sizes | pass, with the `ftrace_size=0` addition |
| Build, both variants | pass: exit 0, 0 lines matching `warning`, `KO_UNCHANGED`, `EMBED_OK` |
| `s3c2410_wdt.ko` vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` | pass (read with `strings`; no `modinfo` on <build-host>) |
| Stripped module trees of both builds identical | pass |
| `unpack_bootimg` payload compare, `verify_image` (as `boot.img`), size 67108864 | pass, both |
| `SHA256SUMS`: old lines kept, new and listed files verify | pass (`sha256sum -c`: all 14 entries OK) |

## Test on the phone (none of this has been run)
0. **Before installing the tarball**, stop udev from autoloading the driver. The module has the alias `of:N*T*Csamsung,exynos2100-wdt`, so an installed rootfs would load it at boot, contrary to "load by hand first". Loading does not start the timer: with `tmr_atboot` 0 (the default) probe calls `s3c2410wdt_stop()`, also stopping one left running by the bootloader. It runs once something opens `/dev/watchdog`.
   ```
   echo 'blacklist s3c2410_wdt' > /etc/modprobe.d/p3s-wdt.conf
   ```
   Also check that no `RuntimeWatchdogSec` is already set. The rescue initramfs carries the module but its `/init` only `insmod`s the UFS ones.
1. Boot, then check the crash log came up: `dmesg | grep -iE 'ramoops|pstore|lockup'`
2. `modprobe s3c2410_wdt`, then `dmesg | tail` and `wdctl`.
3. Hardware reset test, with systemd not yet using the watchdog: `sync; echo . > /dev/watchdog0`. Closing without the magic `V` leaves it running, so the phone should reset after about 30 s. After boot: `ls /sys/fs/pstore` (a hardware reset gives no dmesg record; look for `console-ramoops-0`).
4. Panic path: `sync; echo c > /proc/sysrq-trigger`. Expect a reboot after 10 s and `dmesg-ramoops-*` in `/sys/fs/pstore`.
5. Only if 3 works:
   ```
   mkdir -p /etc/systemd/system.conf.d
   printf '[Manager]\nRuntimeWatchdogSec=30s\nRebootWatchdogSec=80s\n' > /etc/systemd/system.conf.d/10-p3s-watchdog.conf
   echo s3c2410_wdt > /etc/modules-load.d/p3s-wdt.conf
   rm /etc/modprobe.d/p3s-wdt.conf
   systemctl daemon-reexec
   wdctl
   ```

## Risk
Both `-wd` images panic and reboot on a soft or hard lockup from boot, including in the rescue initramfs, and `CMDLINE_FORCE` leaves no bootloader override. To turn it off at runtime: `sysctl kernel.softlockup_panic=0 kernel.hardlockup_panic=0`; otherwise flash a non-`-wd` image.

## Not done / open
- Nothing booted or flashed.
- Until the module is loaded and systemd feeds it, only the software detectors protect the phone. A bus stall like the one on 2026-12-23 may not be recoverable in software; the hardware watchdog is the backstop.
- Whether RAM at 0x8f000000 survives a reset on this phone is unknown.
- The options exist only in the <build-host> `build-wd.sh`, not in `p3s_rescue_defconfig`.
