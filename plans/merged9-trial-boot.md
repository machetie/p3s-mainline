# Trial-boot a new kernel from the `recovery` partition (merged9 first)

2026-12-23. Not run. Needs the owner at the phone (a hang means a battery disconnect) and, for step 2, a USB data
cable to the laptop.

## Why

Every kernel so far was written straight over `boot`. If such a kernel hangs before userspace, the only ways back are
download mode by keys or a battery disconnect followed by the same broken kernel. The volume keys on this unit do not
register in Linux and may be broken (artifact 82), so a bad `boot` image could leave the phone unusable.

The running kernel already has `syscon-reboot-mode` (artifact 91; checked on the phone 2026-12-23:
`mode-recovery = 0x12345604`, `mode-download = 0x12345601`, INFORM3 at `0x1586080c`). So a new kernel can be written
to `recovery`, started once with `systemctl reboot --reboot-argument=recovery`, and `boot` stays untouched until the
new kernel has proved itself. A hang or a rejected image then costs one battery disconnect and the phone starts the old
kernel again.

Unproven (artifact 91, sections 5 to 8): that the bootloader acts on the token; that it accepts our header v3 image
with an `algorithm NONE` footer in `recovery`; that the token is used only once.

## Preconditions

- Owner present, back cover state known, battery above 40 % or on a charger.
- `ls /var/lib/p3s/*.trying` shows nothing (boot guards cleared).
- On the laptop: `backups/partitions-2026-12-23/recovery.img` exists and matches the stock image (artifact 91 says it
  does). Keep it: it is the only copy of the stock recovery.
- Kernel and modules for the trial: merged9 (`out/boot-v103-merged9-hs.img`, `out/modules-v103-merged9.tar.xz`,
  `out/extmods-merged9/`), with `p3s_dpkms.ko` from `out/extmods-panel-s7b/` (byte-identical for merged8a and merged9).
  merged9 and merged8a share vermagic and module layout (artifact 88), and 23 of 24 in-tree modules are identical; the
  one that differs (`ufs-exynos.ko`) is also in the image's own initramfs.

## Steps

1. **Token survives?** (no risk) Plain `systemctl reboot`, then `dmesg | grep reset_reason`. INFORM3 `0x12345600`
   means the token written by the kernel is still there when Linux starts; anything else means the bootloader rewrote
   it (then a recovery token is very likely used once).
2. **Download mode by software** (needs the cable and `heimdall` on the laptop): `systemctl reboot
   --reboot-argument=download`. Pass: the laptop sees the phone (`heimdall detect`), and `heimdall print-pit` restarts
   it into Linux. If the phone shows a warning that wants Volume Up, try the key; if the key is dead, disconnect the
   battery. This step also settles whether the volume keys work electrically.
3. **Write the trial image to `recovery`** (from the running system; `boot` is not touched):
   `sha256sum` the image on the phone; `dd if=/dev/disk/by-partlabel/recovery of=/root/recovery-stock.img bs=4M`
   (second copy of the stock recovery); `dd if=boot-v103-merged9-hs.img of=/dev/disk/by-partlabel/recovery bs=4M
   conv=fsync`; read back and compare.
   If the bootloader later rejects it: repack with `--partition_name recovery`, then as header v2 like the stock
   recovery (artifact 91 section 6).
4. **Modules for the trial kernel.** The module tree under `/usr/lib/modules/7.3.0-p3s-rescue+` is replaced at boot
   from the image's own initramfs (in-tree modules), so only the external ones matter. They are the same files for
   both kernels except `p3s_dpkms.ko`, which is already the s7b build. Nothing to change. Check: the trial kernel must
   not load `exynos2100-acpm-g3d.ko` (merged9 has the clock in the kernel); remove it from any script first.
5. **Trial boot:** `systemctl reboot --reboot-argument=recovery`. Expect the usual 15 s boot. Over SSH:
   `uname -v` (build date of merged9), `dmesg | grep -iE 'acpm|Timeout|G3D|defer|ufs|hibern8'`, PMIC regulators, thermal
   zones, cpufreq, `/sys/kernel/debug/clk/acpm_g3d_shader/clk_rate` (first-boot checks of artifact 88).
   - Hang or black screen for 60 s: disconnect the battery. The next start uses `boot` (merged8a).
   - It starts merged8a instead (`uname -v` unchanged): the bootloader ignored the token or fell back; read
     `reset_reason`, then decide between a v2 repack and the plain overwrite of `boot`.
6. **GPU scaling and suspend checks** on the trial kernel (artifacts 86 and 81), fan on.
7. **Promote:** only after step 5 and 6 pass, write the same image to `boot` (keep `/root/boot-before-merged9.img`),
   reboot normally, and put the stock recovery back or keep merged8a in `recovery` as a spare kernel (owner's choice).

## Stop conditions

Any ACPM timeout or missing PMIC/thermal/cpufreq on the trial kernel; UFS errors; a second hang. Do not write `boot`
after a failed trial.

## Rollback

`recovery`: `dd if=/root/recovery-stock.img of=/dev/disk/by-partlabel/recovery bs=4M conv=fsync` (or the laptop copy).
`boot` is unchanged until step 7.
