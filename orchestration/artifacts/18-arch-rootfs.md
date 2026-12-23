# 18. Arch Linux ARM rootfs v2 (p3s-root)

Built unprivileged on the laptop. No phone contact. **Nothing here has been booted.**

Output: `out/arch-p3s-root-v2.img`, 8589934592 bytes (sparse), sha256 `8111118c7c0e0e45841e32db0a7f7c389a7d66f637e1d36920566c2b760f3ec2` (appended to `out/SHA256SUMS`).
`p3s-flash-rootfs` needs this size and sha256, not the v1 values.

Rebuild: `build/rootfs-v2/build.sh`, then `python3 -I build/rootfs-v2/check.py`. Rebuilding changes the sha256 (new filesystem UUID and timestamps).

## Method
`build.py` copies the original tar members of `build/v103-rescue/alarm.tar` as raw blocks (headers and pax records untouched), drops the 5 replaced ones and appends the new ones. It re-reads the result and compares metadata of every kept member. Then `mke2fs -d`, the two `debugfs` mode fixes from v1 (`fix.cmds`), `e2fsck -fn`, `cmpfs.py`.
Sources: `build/rootfs-v2/overlay/` (text files), `manifest.txt` (every added or replaced path). Initramfs files are read from the shipped `initramfs.cpio`, unmodified; that cpio is byte-identical to the unpacked `out/initramfs.cpio.gz`.

## Added, and why
| What | Why |
|---|---|
| `/root/.ssh/authorized_keys` (0600), `sshd_config.d/10-p3s.conf` | key-only root login. sshd was already enabled in the tarball |
| `/etc/shadow`, `shadow-`: root and alarm `!` | removes default passwords (`shadow-` had only root) |
| `p3s-gadget.service` + `/usr/bin/p3s-gadget-up`, `p3s-gadget-init`, `p3s-gadget.sh` | USB network before sshd. The wrapper rebinds a gadget that exists but has no UDC, which `p3s-gadget-init` alone skips |
| `10-gadget.link`, `05-p3s-usb.network` (Unmanaged) | keep ncm0/rndis0 names and keep networkd off them |
| `serial-getty@ttyGS0` + autologin drop-in, `ttyGS0` in securetty | root console over USB ACM |
| 18 firmware files in `/usr/lib/firmware/brcm{,-p3s}` | Wi-Fi/BT; no name collision with the tarball |
| pcie/gpu helpers and units, **not enabled** | see below |
| `25-wlan.network` | DHCP on wlan*/wlp*; networkd and resolved were already enabled |
| `p3s-growfs.service`, stamp `/var/lib/p3s/rootfs-grown` | grow 8 GiB to the partition; stamp only on success |
| hostname, fstab, `/root/FIRST-BOOT.md` | as requested |
| udev by-name rule; sleep/suspend/hibernate masked | from the upstream recipe; suspend would drop USB |
| `systemd-firstboot.service` masked | it prompts on the console and runs before sysinit |

## Extras beyond the request (veto if unwanted)
The by-name udev rule, masked sleep/suspend/hibernate/hybrid-sleep, masked `systemd-firstboot`, `shadow-` locking, the `--disable-sandbox` advice.
`lib-firmware/MAPPING.txt` was deliberately left out (a note, not firmware).

## Units versus upstream (`scripts/build-rootfs.sh`)
Upstream units, verbatim:

`p3s-gadget.service` (lines 1336-1351):
```
[Unit]
Description=p3s USB Gadget Network Initializer
DefaultDependencies=no
After=local-fs.target
Before=network-pre.target ssh.service
Wants=network-pre.target

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/sbin/p3s-gadget-init

[Install]
WantedBy=sysinit.target
```

`p3s-pcie-wlan.service` (lines 1438-1454):
```
[Unit]
Description=p3s: staged Exynos2100 PCIe0/BCM4389 WLAN bring-up (#52)
After=local-fs.target p3s-gadget.service
Before=NetworkManager.service wpa_supplicant.service
Wants=network-pre.target
ConditionPathExists=/sys/bus/platform/devices/113b0000.pcie/stage

[Service]
Type=oneshot
TimeoutStartSec=30
ExecStart=/usr/sbin/p3s-pcie-init --target 7
RemainAfterExit=yes

[Install]
WantedBy=multi-user.target
```

`p3s-gpu-init.service` (lines 1458-1474):
```
[Unit]
Description=p3s: staged Exynos2100 Mali-G78 Panfrost GPU bring-up (#147)
After=local-fs.target p3s-gadget.service
Before=greetd.service
Wants=local-fs.target
ConditionPathExists=/sys/bus/platform/devices/18500000.gpu/stage

[Service]
Type=oneshot
TimeoutStartSec=30
ExecStart=/usr/sbin/p3s-gpu-init --target 4
RemainAfterExit=yes

[Install]
WantedBy=multi-user.target
```

Differences in ours:
- `p3s-gadget.service`: default dependencies, `Before=sshd.service network.target`, `WantedBy=multi-user.target`, runs the wrapper.
- `p3s-pcie.service` (renamed) and `p3s-gpu-init.service`: `Before=` dropped, `sshd.service` added to `After=`.
- **Both are installed but not enabled** (upstream enables them). The initramfs keeps them opt-in, and a hang would repeat every boot. Enable with `systemctl enable p3s-pcie.service p3s-gpu-init.service`.

## Tools
`check.py` matched a fixed list of candidate command names against the 8 installed scripts; every one found is in the Arch base, and no busybox applet was needed (the list was not derived automatically). The tools `init` syncs in at boot (touch, wlan-try, the accept scripts) were not checked. Absent: `iwd`, `wpa_supplicant`, `iw`, `regulatory.db`. So Wi-Fi association needs packages installed over the SSH proxy first. `dhcpcd` is present.

## Kernel modules
`init` does `rm -rf` then `cp -a` of `/lib/modules/$(uname -r)` into `usr/lib/modules/` on each boot, including the initramfs's `modules.dep{,.bin}` and other `modules.*`. The parent exists in the tarball. No depmod or pre-created directory needed. The UFS modules in `lib/modules/p3s` are not copied (already loaded). The tarball's own 7.1.6 kernel and `/boot` are unused.

`init` also overwrites `p3s-{gadget,pcie,gpu}-init`, `p3s-{pcie,gpu}.sh`, `10-gadget.link` and copies the touch/accept tools on each boot. It does not copy `p3s-gadget.sh` or units. Its firmware sync only copies non-empty files and the initramfs has none.

## Check results
- `e2fsck -fn` clean; label `p3s-root`; state clean; reserved GDT blocks 1023.
- `cmpfs.py` against the new tar: 47319 entries, 0 mode/owner mismatches.
- Used inodes: v1 47283, v2 47331, difference 48 = 46 new entries + 2 directories.
- `authorized_keys` equals the `.pub`; root and alarm locked; `/` is 0755 root.
- All enabled symlinks resolve to regular unit files; `/sbin/init` resolves to `/usr/lib/systemd/systemd`.
- 18 firmware files match `firmware-stock` by sha256. `security.capability` present on `newuidmap`.
- `sh -n` passes on the 8 installed scripts.
- `systemd-analyze verify` on the four units: rc 1, only "Command /usr/bin/p3s-* is not executable" (the laptop has no such files). No syntax or ordering complaints printed. This does not check ordering against the image's units.

## Untested or undetermined
- The gadget is set up once per boot. If the phone boots with no UDC (USB host role), nothing retries: no USB SSH until a reboot (volume-down for rescue).
- Anything added under `usr/lib/modules/$(uname -r)` in the rootfs is deleted on every boot by `init`.
- Booting, switch_root, USB network and SSH after it, both gettys, firstboot masking, growfs, PCIe, GPU, Wi-Fi.
- Kernel has `CONFIG_SECURITY` unset: no Landlock (hence `pacman --disable-sandbox` in FIRST-BOOT.md) and, with `EXT4_FS_SECURITY` unset, file capabilities such as on `newuidmap` are not usable.
- A `pacman -Syu` could later collide with these unowned firmware files if linux-firmware ships the same names.
- `systemd-networkd-wait-online` (enabled in the tarball) will likely time out while no managed link is up; sshd does not wait for it.
- No RTC/network time: set the clock before `pacman-key`.
- Not ported from upstream: touch power udev rule, decon-unmask, fb-unblank, dpms-bl-sync, charge, regdb, wake-log, NetworkManager/greetd setup, journal-to-kmsg, emergency dropbear.
- POSIX ACLs from the tarball are not imported (as in v1).
