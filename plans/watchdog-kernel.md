# Plan: kernel rebuild with watchdog, lockup detection and working crash log

## Why
On 2026-12-23 the phone hung hard (a debugfs regmap dump of the PMU stalled the bus). Nothing rebooted it and
`/sys/fs/pstore` was empty afterwards. The running kernel has `# CONFIG_WATCHDOG is not set`, no soft-lockup
detector, and ramoops fails its first probe (`dmesg record count == 0 (122880 / 131072)`, error -12).
Goal: the next hang reboots the phone by itself and leaves a log.

## Hard rules
- Work only on <build-host> (`<user>@<build-host>`, `/home/<user>/s21Ultra`) and in the laptop project folder.
- **Do not contact the phone**: no ssh to 198.51.100.2 / 192.0.2.187, no adb, no samloader, no flashing.
- Do not change kernel C source. Config, kernel command line and (only if needed) DT status lines.
- Do not overwrite existing files in `out/`. New files get the suffix `-wd`.
- Stop and report what is left after about 60 tool calls. Final message at most 200 words; details go in
  `orchestration/artifacts/25-watchdog-kernel.md`.

## Inputs to read first
- `plans/build-host.md` (how to sync and build).
- `orchestration/artifacts/20-extdisp-config2.md` (how the last build was configured: <build-host> `build.sh` with a
  `scripts/config` line and a `cfg()` check; build dirs `build/v103-extdisp-rescue` and `-hs`).
- `orchestration/artifacts/11-boot-image.md`, `14-*.md`, `16-boot-gcc.md` (how the boot image is packed and where
  the kernel command line comes from).
- `orchestration/artifacts/23-unboundsrv-deep-read.md` lines 55-62 and 160-170 (their watchdog settings).
- Source tree: `src/wt-extdisp` at `3de0e3647`.

## Steps
1. Find the <build-host> `build.sh` used for artifact 20 and copy it to `build-wd.sh` (keep the old one). New build
   dirs: `build/v103-extdisp-wd` (SuperSpeed DTB) and `build/v103-extdisp-wd-hs` (high-speed DTB).
   Check: both old dirs untouched (`ls -ld` mtimes unchanged).
2. Add to the config line:
   `WATCHDOG=y WATCHDOG_CORE=y WATCHDOG_HANDLE_BOOT_ENABLED=y WATCHDOG_SYSFS=y`, `WATCHDOG_NOWAYOUT` off,
   `S3C2410_WATCHDOG=m` (module on purpose: we load it by hand first),
   `LOCKUP_DETECTOR=y SOFTLOCKUP_DETECTOR=y BOOTPARAM_SOFTLOCKUP_PANIC=y`,
   `HARDLOCKUP_DETECTOR=y` with the buddy implementation (`HARDLOCKUP_DETECTOR_BUDDY`, whatever 7.3 calls the
   choice) and `BOOTPARAM_HARDLOCKUP_PANIC=y`, `DETECT_HUNG_TASK=y` (no panic on hung task), `MAGIC_SYSRQ=y`.
   Check: every symbol appears with the requested value in the final `.config` of both builds; report any that
   Kconfig refused and why.
3. Device tree: confirm the exynos2100 DTB that gets embedded has a watchdog node (`samsung,exynos*-wdt`,
   cluster 0) with `status = "okay"`, a compatible that `drivers/watchdog/s3c2410_wdt.c` in this tree matches,
   and the PMU syscon it needs. Decompile the built DTB to check. If the node is missing or disabled, report
   exactly what is missing and stop short of inventing register values; enabling an existing node is allowed.
   Check: `dtc -I dtb -O dts` output quoted in the report.
4. Ramoops: the reserved region is 0x40000 at 0x8f000000. Change the command line to
   `ramoops.record_size=0x10000 ramoops.console_size=0x10000 ramoops.pmsg_size=0x10000` (leaves 0x20000 for
   two dmesg records). Find where the command line is set (CONFIG_CMDLINE, DT `bootargs`, or the boot image
   header) and change it there only. Keep `panic=10 panic_on_oops=1`. Add `softlockup_panic=1`.
   Check: the final command line string quoted from the artifact that carries it; sizes sum to at most 0x40000.
5. Build both variants (`Image dtbs modules`). Check: make exit 0, 0 lines matching `warning`, `s3c2410_wdt.ko`
   present with vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`.
6. Pack exactly as artifact 20 did: `out/boot-v103-extdisp-wd.img`, `out/boot-v103-extdisp-wd-hs.img`,
   `out/modules-v103-extdisp-wd.tar.xz` (all modules, since struct layouts change). Run the same verification
   (`unpack_bootimg` payload compare, `verify_image`, final size 67108864). Append sha256 lines to
   `out/SHA256SUMS` without removing existing lines.
7. Write `orchestration/artifacts/25-watchdog-kernel.md`: what changed, each check and its result, the DT
   finding, the exact commands to load and test the watchdog by hand on the phone
   (`modprobe s3c2410_wdt`, `wdctl`, then systemd `RuntimeWatchdogSec=30s RebootWatchdogSec=80s`), and
   anything not done. Say plainly that nothing was booted.
