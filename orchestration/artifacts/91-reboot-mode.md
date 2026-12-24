# 91. Rebooting p3s into recovery or download mode from software

Researched 2026-12-23, read-only. No device was contacted.

Labels: **[V]** read in source or a file, **[I]** inferred, **[U]** unverified.

`F` = https://github.com/FlopKernel-Series/flop_exynos2100_kernel/blob/dc17ad08a8 (vendor 5.4 fork). `K` = `src/wt-merged8`.

## 0. Short answer

- Register: PMU **INFORM3 = `0x1586080c`** (PMU base `0x15860000` + `0x80c`).
- Recovery `0x12345604`, download `0x12345601`, "bootloader" `0x1234560d` (vendor comment: download mode), normal `0x12345600`.
- **Our tree already has the `syscon-reboot-mode` node.** On a kernel with it bound, no rebuild and no `/dev/mem` is needed:
  `systemctl reboot --reboot-argument=recovery` (or `download`).
- With the driver bound, **a `/dev/mem` write followed by a plain reboot does not work**: the driver overwrites the value with "normal".
- None of this has a test record on this phone.

## 1. Mismatch with the task premise (check this first)

The task says the live device tree has no reboot-mode node. The repository says it should:

- [V] `K/arch/arm64/boot/dts/exynos/exynos2100.dtsi:1457-1464` has `reboot-mode`; the `syscon-reboot` node starts at line 1437. Same in `src/wt-v103` and `src/wt-merged9`.
- [V] `out/exynos2100-p3s.dtb` decompiles with both nodes. `out/boot-v103.img`, `boot-v103-merged7a-hs.img` and `boot-v103-merged9-hs.img` contain the string `mode-recovery`.
- [V] `build/v103/.config`: `BUILTIN_DTB=y`, `BUILTIN_DTB_FORCE=y`, `CMDLINE_FORCE=y`. The kernel uses its own DTB, not the bootloader's.
- [I] Likely cause of the report: the nodes sit two or three levels down, under `.../system-controller@15860000/`, and `/proc/device-tree` is a symlink, so `ls` or `find /proc/device-tree` without `-L` or a trailing slash misses them. It could also be that the running image differs from the ones checked.

Read-only check on the phone:

```sh
find /proc/device-tree/ -name '*reboot*'
ls /sys/bus/platform/drivers/syscon-reboot-mode/
cat /sys/class/reboot-mode/*/reboot_modes   # if present (newer kernels)
```

## 2. Registers and values

| Register | Address | Written by vendor | Meaning | Status |
|---|---|---|---|---|
| INFORM3 (`panic-inform`) | `0x1586080c` | `0x12345600 \| n` on every reboot | boot target | [V] write side; that S-Boot reads it is [I] |
| INFORM2 (`magic-inform`) | `0x15860808` | `0x4E` into bits 23:16 on every reboot; `0x70` on power-off | "not low-power charging" | [V] |
| SYSIP_DAT0 (`reboot-cmd-offset`) | `0x15860810` | `0xFF` recovery, `0xFC` bootloader/fastboot, nothing for download | generic Exynos path | [V] write side; whether S-Boot on this phone reads it is [U] |

Evidence:

- [V] Values: `F/drivers/samsung/sec_reboot.c#L90-L105` (prefix and enum: download `0x01`, upload `0x02`, recovery `0x04`, fota `0x05`, bootloader `0x0d`).
- [V] Command to value: `sec_reboot.c#L364-L369`. A reboot with no command or an unknown one writes `0x12345600`.
- [V] INFORM2: `sec_reboot.c#L79` (`SEC_REBOOT_END_OFFSET 16`), `#L231`, `#L356`; power-off `#L257`.
- [V] SYSIP_DAT0: `F/drivers/power/reset/exynos-reboot.c#L161-L183`. It runs after `sec_reboot` (priority 128 at `#L215`, against 130 at `sec_reboot.c#L442`). `CONFIG_SEC_REBOOT=m` in the Flop p3s defconfig.
- [V] Stock DTB matches: the decompiled DTB of `stock/HZC2-XSA/vendor_boot.img` (the decompile described in `59-exynos2100-vendor-sources.md`), node `samsung,exynos-reboot`, has `reboot-offset <0x3c00>`, `reboot-trigger <0x2>`, `reboot-cmd-offset <0x810>`; all 8 entries of `stock/HZC2-XSA/dtbo.img` have `sec-reboot` with `magic-inform <0x808>`, `panic-inform <0x80c>`.
- [V] Boot logs under `dp/results/` (5 matching lines) all read `RST_STAT=0x40000000 INFORM2=0x4e000000 INFORM3=0x25b7ce71`. The reader is `K/drivers/regulator/s2mps2x-acpm-regulator.c:711-730`.
- Unexplained: the logged `0x4E` is in bits 31:24 of INFORM2, while the vendor writes bits 23:16. [I] S-Boot probably rewrites both registers before Linux starts. If so, INFORM3 is consumed on each boot. This matters for trial boots (section 7) and is not proven.

## 3. How the reset happens, and what mainline does today

Vendor:

- [V] Calls ACPM (`exynos-reboot.c#L191`), then writes `0x2` to PMU `+0x3c00` (SYSTEM_CONFIGURATION, `#L199`). Not PSCI.

Ours:

- [V] `syscon-reboot` writes the same bit: `exynos2100.dtsi:1437-1442`; `drivers/power/reset/syscon-reboot.c` `syscon_restart_handle`. Its default priority 192 is above PSCI's 129 (`drivers/firmware/psci/psci.c:337`), so syscon goes first. No PMIC restart handler is involved. A grep of `drivers/firmware/samsung/` for reboot, restart or sys-off handlers found none, so no ACPM notification like the vendor's was found there.
- [V] `syscon-reboot-mode` is a reboot notifier (`drivers/power/reset/reboot-mode.c:214-215`), run from `kernel_restart_prepare()` before the reset. A NULL command is treated as `"normal"` (`:83`), so a plain reboot writes `0x12345600`, full 32-bit mask. An unknown command writes nothing.
- [V] `emergency_restart()` (panic) does not run reboot notifiers, so INFORM3 is left as it was. [I] The same holds for a watchdog reset, which runs no kernel code.

Do INFORM registers survive? [I] Yes across this software reset: the vendor design depends on it. Not measured here.

[V] Exynos2100 PMU takes plain MMIO writes (comment at `drivers/soc/samsung/exynos-pmu.c:476-485`), so `/dev/mem` needs no SMC.

## 4. Device tree and config (already in place)

No change is needed. Current node, inside `pmu_system_controller: system-controller@15860000` (`compatible = "samsung,exynos2100-pmu", "syscon", "simple-mfd"`):

```dts
reboot_mode: reboot-mode {
	compatible = "syscon-reboot-mode";
	offset = <0x80c>;		/* INFORM3; mask defaults to 0xffffffff */
	mode-normal = <0x12345600>;
	mode-download = <0x12345601>;
	mode-recovery = <0x12345604>;
	mode-bootloader = <0x1234560d>;
};
```

Symbols: `CONFIG_POWER_RESET`, `POWER_RESET_SYSCON`, `REBOOT_MODE`, `SYSCON_REBOOT_MODE`. All `=y` in `build/v103/.config`, `build/v103-extdisp/.config`, `build/v103-rescue/.config`; `SYSCON_REBOOT_MODE=y` also at `K/arch/arm64/configs/p3s_rescue_defconfig:143`. [U] No `.config` for the merged builds was found locally; the driver name string is in the merged9 image [I enabled].

Optional later: also writing `0xFF`/`0xFC` to `0x810` and `0x4E` to INFORM2[23:16] would copy the vendor fully. One `syscon-reboot-mode` node handles one register, so add these only if `0x80c` alone proves insufficient.

## 5. Manual procedure for the running kernel

One procedure covers both cases (driver bound or not). Run on the phone only. Write the token, then pass the matching argument to the reboot:

```sh
# download: 0x12345601 + "download"; recovery: 0x12345604 + "recovery"
python3 -c '
import mmap, os, struct
fd = os.open("/dev/mem", os.O_RDWR | os.O_SYNC)
m = mmap.mmap(fd, 0x1000, offset=0x15860000)
struct.pack_into("<I", m, 0x80c, 0x12345601)
print(hex(struct.unpack_from("<I", m, 0x80c)[0]))
'
systemctl reboot --reboot-argument=download
```

If the driver is bound it writes the same value again (the `/dev/mem` step is then redundant). If not, the written value stands. **Never follow the write with a plain reboot.** Stop if the printed value differs.

**Bug in the tree:** `K/p3s-rescue/initramfs/usr/sbin/p3s-reboot-recovery` writes `0x12345604` with devmem and then runs `busybox reboot -f`. That reaches `kernel_restart(NULL)`, so on a kernel with the driver bound the token is replaced by "normal" [I, from the code above]. `p3s-rescue/docs/boot-failure-triage.md:285` describes a helper that passes `"recovery"` to `reboot()` instead; the script no longer matches that. Commits `cecb3350d` and `4f753c237` (messages and diffs read) introduced the devmem form; neither records an on-device result. `cecb3350d` replaced `reboot recovery`.

Risks:

- Stock recovery is still in `recovery` ([V] sha256 of `backups/partitions-2026-12-23/recovery.img` equals `stock/HZC2-XSA/recovery.img`). [I] It waits at a menu driven by keys. [U] That leaving it needs keys is not tested; keep it out of any first experiment.
- [U] Whether software-entered download mode goes straight to the flashing screen or first shows a warning needing Volume Up. Newer updates may also change download mode (`05-tooling-firmware.md:56`).
- Never write `0x12345602` (upload), `forceupload` or debug-level values (`0xabc...`). [U] A wrong value's effect is unknown.

### Leaving download or upload mode without keys

| Way | Mode | Status |
|---|---|---|
| Odin-protocol session end with reboot over USB: `heimdall print-pit` reboots by default unless `--no-reboot` | download | [V] [Heimdall source](https://raw.githubusercontent.com/Benjamin-Dobell/Heimdall/master/heimdall/source/PrintPitAction.cpp); [U] on this phone |
| Flashing with heimdall/odin4/samloader and letting it reboot | download | [I] |
| Upload-protocol `PoWeRdOwN` message | upload | [U] one third-party code reading ([blog](https://hexdetective.blogspot.ru)), seen only as a search summary; do not rely on it |
| Vendor kernel source | both | no software exit found |
| Battery drain | both | [I] last resort, slow or never with a charger attached |

Keys (Volume Down + Power about 7 s) are what the local docs use; they cannot be relied on here.

## 6. Booting a custom image from `recovery`

- [V] Stock `recovery.img`: **header v2** with embedded ramdisk (about 25.8 MB), DTB (390 KB) and `recovery_dtbo` (2.4 MB). Stock `boot.img` is **v3**, which carries no DTB (stock DTB is in `vendor_boot`).
- [V] Stock `vbmeta.img` has a **chain descriptor** for `recovery` (rollback location 6, RSA4096 key) and a hash descriptor for `boot`; flags 0. Our images use an `algorithm NONE` footer with partition name `boot` (`11-boot-image.md`). For `recovery` use `--partition_name recovery`. [U] Whether unlocked S-Boot accepts that in `recovery`.
- [U] Whether S-Boot accepts a v3 image from `recovery`. The conservative route is a v2 repack that mirrors stock: same load addresses, stock DTB and `recovery_dtbo`, `SEANDROIDENFORCE` tail.
- [I] The bootloader's command line and DT do not affect our kernel (`CMDLINE_FORCE`, `BUILTIN_DTB_FORCE`). S-Boot still has to parse the image and may apply `recovery_dtbo` to its own DTB before jumping.
- [V] Partition image size is 67108864 bytes, the same as `boot`.
- Note: `p3s-rescue/docs/boot-failure-triage.md:275-276` records, on another unit with TWRP in `recovery`, an automatic fallback to TWRP when the kernel in `boot` failed to start. It says once a kernel had started, `boot` was retried unless keys or the PMU token were used. [U] here.

## 7. Risk ranking and first experiment

Lowest to highest risk:

1. Read-only checks (section 1).
2. Plain `systemctl reboot` and reading the next `reset_reason` line.
3. `--reboot-argument=download` with a PC data cable attached and `heimdall` ready. Risk: a warning screen or a host that does not see the phone, then keys are needed.
4. `--reboot-argument=recovery` with a test image in `recovery`. Risk: S-Boot rejects the image or shows an error screen, or the token persists and the kernel loops.
5. `--reboot-argument=recovery` with stock recovery still in place ([U] probably needs keys to leave), or `/dev/mem` values not listed above. Avoid.

**Recommended first experiment (no key needed):** run the section 1 checks (this is where the new information is), then one plain `systemctl reboot`, then `dmesg | grep reset_reason`. The existing logs already show `0x25b7ce71`, so a repeat of that is the likely reading.

- INFORM3 = `0x12345600`: the driver wrote it and it survived into Linux. The write path works, but S-Boot does not consume the token, so plan for a persistent recovery token.
- INFORM3 = something else (as in the old logs): [I] S-Boot rewrites it, or the driver did not write. The sysfs check separates the two. This supports, but does not prove, that a token is used only once.

This does not prove that S-Boot acts on the value. That needs experiment 3, which carries some key-press risk; no experiment that changes the boot target is guaranteed key-free. Before experiment 4, have the trial image write `0x12345600` to INFORM3 as its first userspace step, so a later panic or watchdog reset goes back to `boot`. That does not cover a crash before userspace.

## 8. Gaps

- S-Boot itself was not examined (no bootloader binary in the backups).
- No record found that `--reboot-argument=download` or `recovery` was tried on this phone. `23-unboundsrv-deep-read.md:155` cites another project's how-to giving the download command; no test record for it was checked.
- Vendor source read is a third-party fork, not Samsung's original drop.
