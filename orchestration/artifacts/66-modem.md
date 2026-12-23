# 66. `merged7-modem`: s5123ap (cpif) modem on top of merged6

2026-12-23. **Built and packed only. The phone was not contacted; nothing was flashed, booted or powered.**
Labels: **[V]** verified here, **[I]** inferred, **[A]** assumed.

## Outputs
| File | sha256 |
|---|---|
| `out/boot-v103-merged7m-hs.img` | `308793b737f41ffc96959006e63e0a49d2e3de8e9657a9a52cc7d10841ed7b47` |
| `out/modules-v103-merged7m.tar.xz` (23 = merged6's 22 + `exynos-cpboot.ko`) | `42334be92fcb22b067c3057dc0c5f7c25762bc96a40fff15fb7e817db09bba4f` |
| `out/extmods-merged7m/p3s_dp.ko` (= merged6) | `79230212bb89c9654c59377f8d2a6c2c84a8fca1b85b3a5e28a7194eab37dd18` |
| `out/extmods-merged7m/p3s_dpkms.ko` (= merged6) | `00cc838a1aee05b98521cf052f7efe14d3e4ef555bbff5da4ae56d1b7670ecfc` |
| `out/extmods-merged7m/exynos2100-acpm-mif.ko` | `9c0cba1b8e4d3ef1f14ecca8f5b8d5f32fccc13dd18a69d5f7cb8612bc6b5e02` |
| `out/extmods-merged7m/p3s_clkpeek.ko` | `80b0d3b30b6024f6fd8b8ca2097ff2bb3a29724eee5941396d0b26a411be673a` |

All appended to `out/SHA256SUMS`; `sha256sum -c` passes. [V]

## Source
Branch `merged7-modem` from `07f5db54a`, worktree `src/wt-merged7-modem` (laptop and <build-host>, both at `315de71f5`).
`wt-merged6` untouched: `git diff | sha256sum` still `05898105...e655e` on laptop and <build-host>. [V]

| Commit | Content |
|---|---|
| `f53d67ebd` | merged6's uncommitted diff; `sha256sum` of the staged diff = `05898105...e655e` as in artifact 61 |
| `1cbf105a9` | `drivers/soc/samsung/`: `exynos-cpboot.c`, Kconfig, Makefile |
| `eddf235ee` | p3s DTS, `exynos2100.dtsi`, `s2mps2x-acpm-regulator.c` (`buck7s`) |
| `4a1c4ffbb` | `p3s-modemd`, `p3s-modem.service`, `test-cpboot.sh`, `test-modemd.sh` |
| `e1f673212` | **ours**: RF rail off until the CP is powered |
| `315de71f5` | **ours**: regulator mocks in `test-cpboot.sh` |

Upstream: [`feat/cp-ipc-252`](https://github.com/omnipha/linux-samsung-s21-exynos2100/compare/4e96a5b7b...feat/cp-ipc-252)
tip `2b65fdecd`. Applied as a tree diff against `4e96a5b7b` (our clones are shallow, so no cherry-pick). No conflicts.
Not taken: defconfig, `initramfs/init`, `build*.sh`, CI, docs, and the MT7612U USB Wi-Fi options (#257). Our typec,
idle PMU, charger, simpledrm, CMA and DP changes are in the base and no cp commit touches those files except the
p3s DTS, which applied cleanly. [V]

## Config
`scripts/diffconfig` against merged6, complete: `+EXYNOS_CPBOOT m`. [V] (`NET`, `MFD_SYSCON` were already on.)
Set in `build/v103-merged7m-hs/build-merged.sh` (<build-host>) with a `MODEM_CONFIG_OK` check.

## Build evidence
| Check | Result |
|---|---|
| Build (`-hs exynos2100-p3s-hs`, rc=0) | `BUILD_OK`, `EMBED_OK`, `KO_UNCHANGED`, all config checks, `KREL=7.3.0-p3s-rescue+` |
| `warning` lines | kernel 0; four external modules with `W=1` 0; `exynos-cpboot.o`, regulator object with `W=1` no output |
| `checkpatch --strict` on the rail commit | 0 errors, 4 warnings (commit message form only) |
| Modules | the 22 of merged6 byte-identical; one added |
| `avbtool verify_image` (as `boot.img`) | pass, NONE; size 67108864; header args as merged6; kernel and ramdisk `cmp` equal |
| `test-modemd.sh` | 51 passed, 0 failed |
| `test-cpboot.sh` | 18 passed, 0 failed **with `CONFIG_EXYNOS_CPBOOT=y` added to the defconfig of a temporary copy**. On the branch as committed it fails that one wiring check and skips the rest |

`p3s_dp`/`p3s_dpkms` were built from <build-host> `dp-merged6/` sources, **not** today's laptop `dp/p3s_dp`: another worker
was adding DP audio there (modified 14:11-14:12, artifact 68). If that work must ride along, rebuild against
`build/v103-merged7m-hs`. The display `.ko` here are byte-identical to merged6's.

## Safety review
| Question | Answer |
|---|---|
| CP powered at boot? | **No.** `exynos_cpboot_probe` (`drivers/soc/samsung/exynos-cpboot.c:3096`, IRQs `:3092`) maps registers, looks up memory and IRQs (`IRQF_NO_AUTOEN`), registers `/dev/cp_rmem0/1`; no PMU, SMC, mailbox or shared-memory write. Power only via sysfs `cp_power` (`:2753`) with `CAP_SYS_ADMIN`. [V code] |
| Loaded at boot? | Yes: `=m`, but udev will autoload it from the DT alias. That runs only the inert probe. [V alias; I autoload] The `.ko` is also inside the embedded initramfs, but its `init` only `insmod`s named UFS modules (`build/v103-rescue/work/fix/p3s-rescue/initramfs/init:52`; no udev/mdev/modprobe), so to prevent even the probe: `echo 'blacklist exynos-cpboot' > /etc/modprobe.d/p3s-modem.conf` |
| Regulators | Upstream makes `vdd_lldo1s` (S2MPS24 BUCK7S, 1.1 V, CTRL 0x2d) `regulator-always-on`, i.e. switched on at every boot; upstream [`6001edc48`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/6001edc48) measured it **off** as booted. **Changed**: it is now cpboot's `vddrf` supply, enabled by `cp_power` 1/2/3, disabled by 0 (`exynos-cpboot.c:2728,2753,3166`; `exynos2100-p3s.dts:804,927-928`). [V code] **This is the one piece upstream never ran**; upstream's tested configuration has the rail on from boot. Residual: if a bootloader left it on, the regulator core switches the unused rail off late in boot (merged6 does not register it at all). [I] Nothing else in our DT refers to it; what else it feeds physically is not known. [A: RF only, per upstream] |
| GPIO | One new pin state (`exynos2100-p3s.dts:416`, node `:927`): `gpa1-5` as EINT input, no pull (SIM tray detect), applied when the driver binds. Our DT uses `gpa1-6` and `gpa1-0` for other interrupts, not 5. [V] |
| Reserved memory | `reserved-memory` of the built `-hs` DTB is identical to merged6's (phandles aside); the DTS change only adds labels. 64 MiB CMA node unchanged. [V] CMA address at runtime not checked |
| Other DT | adds `mailbox@15940000` (no driver binds it) and `modem@14020000`. [V DTB diff] |
| PMU sharing with idle code | cpboot uses regmap `SYSTEM_OUT`, `CP_*`; our idle handshake uses other registers. [I, artifact 57] |
| Missing firmware | No `request_firmware`. Firmware is read by the daemon from the `radio` partition. Without the daemon nothing needs it. If `radio`/`efs` cannot be read, `boot_cp` (`p3s-modemd:2119`; reads at `:268`, `:312`) raises before touching `cp_power`. [V code order] |
| Hang or panic risk **once powered** | PMU waits are bounded (`exynos-cpboot.c:469`, 500000 x 1 us each), bootloader wait 2 s, SMC continue loop bounded; process context, so softlockup panic is unlikely. [V/I] A hang inside an EL3 SMC, or an S2MPU fault on a CP memory access, would not be bounded. [A] We boot with `softlockup_panic=1`: keep the watchdog and crash log in mind |
| Opt-in | sysfs `cp_power` plus a service that is not installed or enabled. No module parameter added |
| Driver review depth | The 3200-line driver was read only at probe, power, PMU, SMC and rmem paths |

## Userspace runbook

### 0. Before anything
- **Precondition: establish this phone's board revision** (`sys_rev`) before the radio is powered, or have the owner
  accept the default 22 knowingly (artifact 57; see step 3).
- The SIM must have **PIN disabled**: the daemon declares `SendPin` (`p3s-modemd:1249`) but no handler was found, so it should answer
  unsupported. [I]
- **RF**: treat the radio as transmitting from the moment the daemon starts. The claim "nothing transmits until the
  SIM registers" is **not verified**: a modem searches and can register or camp for emergency service on its own. Fit
  antennas/body as normal; do not run it with the phone opened.
- **Backup first** (read-only), and copy off the phone:
  `for p in efs radio sec_efs cpefs; do dd if=/dev/disk/by-partlabel/$p of=/root/$p-premodem.img bs=4M; sha256sum /root/$p-premodem.img; done`
  Laptop copies already exist in `backups/partitions-2026-12-23/`. [V]

### 1. Install the kernel
As artifact 61 "Install", with the merged7m names; rollback pair is merged6. Then `depmod -a`. Keep
`/etc/modprobe.d` blacklist for the very first boot if you want the driver absent too.

First-boot checks (nothing powered):

| Command | Expected |
|---|---|
| `dmesg \| grep -i cpboot` | `Exynos 2100 s5123ap cpboot registered (boot-inert)` |
| `cat /sys/devices/platform/soc@0/14020000.modem/cp_power` | `0` |
| `ls /dev/cp_rmem* ; ip link` | two nodes; **no** `rmnet0` yet |
| `dmesg \| grep -i 'cma\|vdd_lldo1s'`, again after 60 s | CMA as on merged6; **no** `vdd_lldo1s: disabling`. If it appears, our bootloader leaves the rail on and merged7m switches it off, unlike merged6: stop and report |

With the blacklist in place there is no cpboot line, sysfs node or `/dev/cp_rmem*` until `modprobe exynos-cpboot`.

### 2. Packages (Arch Linux ARM aarch64, repo databases checked today [V])
`python` (core 3.14.10), `e2fsprogs` for `debugfs` (core 1.47.4), `iproute2`, `networkmanager` (extra 1.58.1).
`python-gobject` (extra 3.58.2) only for the ModemManager D-Bus stand-in.
**No** libsamsung-ipc, oFono or modem.bin extraction: `p3s-modemd` speaks SIPC itself, reads the firmware from the
`radio` partition and reads `nv_data.bin` and `root/FLL.bin` from `efs` with `debugfs -R cat` (no `-w`); its NV
working copy is in `/run/p3s-modem`. All partition opens are read-only. [V grep of daemon; not a full audit]
Keep `ModemManager.service` **masked**. The real one cannot drive this modem and owns the same D-Bus name.

Partition names `radio` (73400320 B, has a `TOC/BOOT/MAIN/VSS/NV` table) and `efs` (20 MiB ext4, holds
`nv_data.bin` 1 MiB and `root/FLL.bin` 144 B) were checked on the laptop backups. [V] That the phone exposes them as
`/dev/disk/by-partlabel/{radio,efs}` is [I]; `ls -l` them first. `efs` should not be mounted read-write meanwhile.

### 3. Install the daemon (from the laptop worktree)
```
install -m755 p3s-rescue/scripts/p3s-modemd /usr/local/sbin/p3s-modemd
printf 'P3S_MODEM_APN=%s\n' "<APN from the owner>" > /etc/default/p3s-modem
```
**Set the APN before the first start**: the default is `internet` and it is used in the LTE attach. Other knobs:
`P3S_MODEM_MODE=auto|lte|gsm`, `P3S_MODEM_SYS_REV`, `P3S_MODEM_DS_DET` (default 1 = dual SIM).

`sys_rev` defaults to `0x16` (22). Our `dtbo` has overlays for board revisions 2..15, 16, 17, 18, 19, 20, 21 and
22..32, so 22 is plausible for a retail unit, but **this phone's revision is unknown**. [A] Check it first (bootloader
screen or stock `ro.boot.hardware.revision`); this is the step 0 precondition.

Do **not** enable the unit at first. `systemctl enable` also creates the
`dbus-org.freedesktop.ModemManager1.service` alias, which can collide with the masked unit [I], and a boot-time start
removes the inert boot.

### 4. First run, foreground, over SSH (not over the cellular link)
```
modprobe exynos-cpboot
/usr/local/sbin/p3s-modemd --no-net --no-mm-dbus        # attaches and gets an IP, but configures no interface
```
`--no-net` is **not** registration-only: LTE/GSM attach and PDP activation still happen (`p3s-modemd:2814-2890`), so
it uses the SIM's data plan; only addresses, routes and DNS are skipped (`:2738`). Ctrl-C (SIGINT, `:2815-2816`)
stops it and teardown writes `cp_power=0` (`:2945`). When that works, run with `--no-mm-dbus` (configures `rmnet0` through NetworkManager as
a `generic` connection `p3s-modem`, route metric 700, so Wi-Fi stays preferred). Interface: `rmnet0`, raw IP. If NetworkManager does not see `rmnet0`,
the daemon falls back to `ip` and **rewrites `/etc/resolv.conf`** (`:939-975`); save a copy first.
```
ip -4 addr show rmnet0; ip route; ping -I rmnet0 -c4 1.1.1.1
cat /sys/devices/platform/soc@0/14020000.modem/{status,sbd_stats}
```
Later, for desktop indicators and autostart: install `p3s-rescue/systemd/p3s-modem.service` to
`/etc/systemd/system/`, `systemctl daemon-reload`, `systemctl start p3s-modem` (needs `python-gobject`).

After the first `cp_power` power-up and again after stopping:
`grep vdd_lldo1s /sys/kernel/debug/regulator/regulator_summary` must show it enabled (use count 1), then disabled.
`cp_power` reading `0` does not prove the rail is off (error paths keep it on until `echo 0 > cp_power` succeeds).
If there is no PLMN or registration, suspect this rail first; the fallback is upstream's `regulator-always-on` in
the `buck7s` node (`exynos2100-p3s.dts:804`), which needs a rebuild.

### 5. Expected lines
| Where | Line |
|---|---|
| dmesg | `SMC auth mode=... -> err=0 (tries=N)` (several) |
| dmesg | `SBD IPC enabled (N ch, M netdevs, pktproc_dl=1)` |
| daemon | `cp_power=1 + umts_boot0 handshake OK` |
| daemon | `CP booted (phone_start=1 reset_req=N)` |
| daemon | `SIM INIT_DONE on umts_ipc0` (or `ipc1`, second slot) |
| daemon | `net configured via NetworkManager (rmnet0, metric=700, ...)` |

Failures: `CP bootloader timeout (cp2ap_status=...)`, `CP phone_start=1 timeout`,
`LTE attach did not register within 30.0s` (then GSM fallback).

### 6. Stop conditions
Stop = Ctrl-C / `systemctl stop p3s-modem`, then confirm `cp_power` reads `0`; if not, `echo 0 > .../cp_power`.
**Always do this before reboot or poweroff**: driver removal does not power the CP down.
- Any thermal zone above 80 C, or rising steadily for 2 min (`grep . /sys/class/thermal/thermal_zone*/temp`); check
  the back of the phone by hand. The modem's own heat is not visible in our zones. [A threshold]
- `SMC auth ... err` other than 0, `ETIMEDOUT`/`EIO` on `cp_power`, SError, oops, or repeated CP crash lines.
- Daemon restart loop (unit has `Restart=on-failure`, 10 s): stop it; each try re-powers the CP.
- Display, USB or charging misbehaves after `cp_power=1` (the new rail or CP traffic).
- No SIM / no registration after two attempts: stop, do not leave it searching.

### Known limits (upstream claims)
LTE and GSM data, IPv4 and IPv6 reported working on the author's unit; 5G untested; no voice calls or SMS.
[V claim, [#253](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/253)] Nothing here was run on our
phone. Suspend interaction untested.
