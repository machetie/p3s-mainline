# 23 - Deep read of papadopouloskyriakos/unboundsrv

Date 2026-12-23. Read only: nothing built, run from the repo, flashed or sent to a phone.
Repo at `2a2161de`, clone in `/tmp/claude-1000/s/567814086368/scratchpad/unboundsrv` (may be cleared).
`U:` = path in that clone. `T:` = `src/wt-extdisp` (our tree, `3de0e3647`). `howto` = `U:docs/howto.md`.

Their measurements are on omnipha `352f6637c` with their own thermal driver. Our base `4e96a5b7b` is 134 commits ahead of that (GitHub compare). Do not assume their numbers carry over.

## 0. Mismatches between our stated state and our files (check on the phone first)

Judged from the laptop `.config` (`build/v103-extdisp/.config`) and artifacts 12, 13, 20. The flashed build was made on <build-host> with extra options, so confirm with `zcat /proc/config.gz`.

| Claim / assumption | What the files say |
|---|---|
| "0003 (watchdog)" is in | Source is applied, but `# CONFIG_WATCHDOG is not set` (`.config:2576`), and artifact 20 adds no watchdog option or `s3c2410_wdt` module. We very likely have **no hardware watchdog**. Check `ls /dev/watchdog*`. |
| A USB-C dock gives Ethernet | `CONFIG_USB_RTL8152` and `CONFIG_USB_USBNET` are not set. RTL8153 and AX88179 docks would have no network. |
| USB is "limited to high speed in our fallback image" | Consistent with artifact 15 (`-hs` DTB). |

## 1. Heat, power, stability

### Cooling and temperatures (`howto:598-637`)
30 min soak, all cores plus disk. Throttle point 70 C.

| Setup | chip avg/peak | idle |
|---|---|---|
| no cooling | 89/92 | 46-54 |
| heatsink+fan, screen down, charging | 83/88, rising | 39-42 |
| same, on edge, battery at rest | 78/79 flat | 38-41 |
| same, hours later | 83/**98**, rising | 42 |
| closed network rack | 86/87 | 55-59 |
| rack, +2 cores of containers | 91/93 | 60-61 |

- Hardware: 100x69x36 mm aluminium heatsink on an ARCTIC TP-3 pad at the USB-C end of the back, two strap ties, Noctua NF-A8 5V fan powered from the dock (`howto:633-637`). The SoC is behind the camera bump. The heatsink only reaches up to it; a second small one is not fitted.
- Standing on the edge without buttons is better than lying screen-down (`howto:607-608`).
- Average clocks little/mid/big (GHz) under load: run 2 (edge, battery at rest) 1.44/1.44/1.34; run 5 (rack plus containers) 0.46/1.14/0.76 (`howto:603`).
- `docs/img/status-page.svg`, under load: CPU zones 81/82/81, g3d 69, isp 74, npu 73, and an unlabelled 75 (presumably cp). So sensor 3 read sane values on their phone, which bears on the open GPU critical trip (artifact 13 B1) and on S4. Caveat: their driver does not send `tz_control` by default; ours does.
- Trip points tried (`howto:629-631`): 85 C reached 96 C in 6 min, 80 C reached 97 C in 3 min, 75 C settled at 86-89 C with less total clock than 70 C. **Keep 70.**
- Step-wise throttling does not reliably hold the mid cluster (`howto:606-615`). The high 90s are possible under sustained load.
- Idle 46-54 C with no CPU idle states (`howto:588-590`). Ours is 70-80 C **without** cpufreq. With cpufreq loaded we should expect to approach their figure (inference, not measured here). If we do not, look for something else.

### cpufreq and thermal settings
- Governor schedutil (`U:scripts/kernel-config-unbound.sh`, `CPU_FREQ_DEFAULT_GOV_SCHEDUTIL`). Step-wise thermal governor.
- Little 400-2210 MHz; mid and prime capped at 2080 MHz because mainline has no over-current monitor (`patches/0002`, driver comment and tables).
- Zones big/mid/little: passive 70, hot 95, critical 110, hysteresis 2 C, polling 1000 ms / passive 50 ms (`patches/0002`, dtsi hunk). g3d/isp/npu/cp are monitor only. Our `83fb31ede` already carries the CPU values.
- Userspace layer (`U:scripts/phone/rootfs/etc/default/p3s-watchdog`): warn at 95 C; power off after 90 s at 102 C; check every 30 s. It also logs an error if there are no thermal zones or no cpufreq policy (`U:scripts/phone/p3s-watchdog:95-100`). That second check is worth having because nothing autoloads our cpufreq module.
- Modules loaded at boot: `exynos_acpm_thermal`, then `exynos2100_acpm_cpufreq` (`U:scripts/build-rootfs.sh:173-174`).
- Load test: `p3s-soak [minutes] [csv]`, CSV every 10 s (`U:scripts/phone/p3s-soak`).

### Battery and charging
`U:scripts/phone/p3s-charge-limit`, defaults in `p3s-charge-limit.default`:
- `HIGH=80 LOW=75 HOLD_MV=4150`, plus code defaults `FULL_MV=4400 DRAIN_MARGIN=2 DRAIN_INPUT_UA=100000 INTERVAL=60` (script lines 36-37).
- There is no charge threshold and no bypass mode. It moves the MAX77705 float voltage: at 80 % set 4.15 V, at 75 % set 4.40 V. Above 82 % it also drops the input limit to 100 mA so the battery drains (lines 134-146).
- Measured: a lower hold voltage makes the battery cycle all day (0.85 A discharge at 4.00 V, 0.15 A and falling at 4.15 V; lines 7-12).
- **On our kernel the sysfs write cannot work.** `T:drivers/power/supply/max77705_charger.c:462-471` marks only the two current properties writable. The script then writes register 0xBB (CNFG_04, bits 5:0) on **`/dev/i2c-1`, address 0x69**, after unlocking via 0xBD bits 3:2, with `I2C_SLAVE_FORCE` (lines 31-33, 67-85). Confirm the bus number first (`ls /sys/bus/i2c/devices/*-0069`); a wrong bus means raw writes to another chip. `CONFIG_I2C_CHARDEV=y` in our tree.
- The kernel restores full voltage after each reboot until the service starts (lines 20-21). The chip relocks the register after detach/re-attach (lines 74-75).
- Nothing in the repo discusses removing the battery. The guide only treats it as a UPS. A flat battery followed by power return is untested (`howto:643-644`).

### Watchdog
- SoC cluster-0 timer (`s3c2410_wdt`). systemd `RuntimeWatchdogSec=30s`, `RebootWatchdogSec=80s`; hardware maximum 82 s (`U:.../system.conf.d/10-p3s-watchdog.conf`).
- Kernel options: `WATCHDOG WATCHDOG_CORE WATCHDOG_HANDLE_BOOT_ENABLED WATCHDOG_SYSFS`, `NOWAYOUT` off, `S3C2410_WATCHDOG=m` (`U:scripts/kernel-config-unbound.sh:47-48`), module in `modules-load.d`.
- Tested with a deliberate panic: back on the network 69 s later (`howto:390`).
- The clock gate is in CMU_PERIS, which has no driver and is left running by the bootloader (`patches/0003` DT comment). Our tree has no PERIS driver either, so nothing should gate it (inference from grep).

### Uptime, crashes, fixes
- **No long uptime.** "A 24-hour run is not done yet" (`howto:638`); "months of uptime" untested (`howto:643-644`).
- Crashes and hangs they record:
  1. Docker `live-restore` on: reboot hangs until the watchdog fires (133 s instead of 45; commit `c04d831`, `howto:374-377`). Fix: `"live-restore": false`.
  2. Getty on `ttyGS0` with no USB host: PID 1 hangs (`U:scripts/build-rootfs.sh:240-245`). See section 5.
  3. xHCI "Host System Error" once during a dock hub reset (`howto:578-580`).
  4. A phone hung while attached as a USB gadget stalled the PC's xHCI (`howto:355-357`; fix is detaching the gadget at shutdown, `build-rootfs.sh:124-140`).
  5. The EVT0 modem power-on sequence stops the power-management firmware answering until reboot (`U:modules/p3s-cpif/README.md:29-31`).
- **CPU hotplug: not mentioned anywhere.** Our panic is not addressed by this repo. They mask sleep/suspend/hibernate (`build-rootfs.sh:246`), as we do. No suspend, no idle states.
- logind ignores the power key so a touch does not shut the server down (`logind.conf.d/10-p3s-keys.conf`).

## 2. USB and DisplayPort

### SuperSpeed (`patches/0001`)
Adds the USB3 PHY and `maximum-speed = "super-speed"` to the p3s DTS; applies a post-lock tune; re-runs PIPE3 init when the plug orientation changes (the PHY is set up once at boot before orientation is known). We already have it, plus our `df4941022` fix for `pipe3_ready`.

Verified conditions:
- PINE64 PinePhone Pro USB-C dock (Genesys GL3523 hub, RTL8153) with a PD charger: about 940 Mbit/s; 961/903 after recovery (`howto:90-95`, `howto:576-577`).
- Storage through USB3 is **not** measured. The TBS tuner was never plugged in. No other hubs reported.
- Role: `dr_mode="otg"`, default peripheral, role switch from `max77705_typec`. Gadget to a PC and host on a dock both work. Device attached at boot works for the dock; `rtl8153a-4.fw` must be in the initramfs because built-in r8152 asks about 2 s into boot (`U:scripts/build-rescue.sh:87-94`).
- Restarting the host controller from userspace: write `none` then `host` to `/sys/class/usb_role/*/role` (`p3s-usb3-recover:127-132`).
- Known failures, all relevant to a self-powered monitor or a dock with PD:
  - **Power present before the phone is host**: the dock offers USB2 only. Re-attach, role swaps, alt mode and bus reset did not help; only a hub-chip reset did (`U:scripts/phone/p3s-usb3-recover:1-18`, commit `4191b94`, 3 of 3). The script resets Genesys hubs only (vendor request 0x40/0x81, wValue 3).
  - **Start triggered by the charger**: MAX77705 reports "nothing attached" although VBUS is present: no USB devices, 500 mA charging. `p3s-usbc-recover` detects BC_STATUS bit 7 set with CC_STATUS0 bits 2:0 zero, writes register 0x80 = 0x0F on i2c-1 address 0x25, then restores charger limits (`U:scripts/phone/p3s-usbc-recover`; tested 3 times, commit `27c0bd1`). This is bootloader behaviour, so it should apply to us.
  - Dell WD22TB4 hub hidden until DP alt mode: handled by 0001 but **not retested end to end** (`howto:581-582`).
- A dock attached at boot means no UDC. The port's old init then never loaded UFS (`build-rescue.sh:66-69`). Our init already fixes this (`packaging/b35408fd2-init.patch`).

### DP alt-mode entry, precisely
Already in artifacts 12 section 5 and 13 N1/N2; nothing in the repo changes that analysis. It sends VDMs through the MAX77705 mailbox (opcode 0x48) 3 s after becoming data host while power sink: Discover Identity, SVIDs, Modes, Enter, DP Status, DP Configure (pin D, else C). The reply to DP Status is discarded. No typec altmode registration, no HPD, no AUX, no PHY lane setup, no DP signal. Purpose: make docks expose their USB hub.

Further DisplayPort work by the author: **none found**. A grep for displayport, hpd, aux, s2mpu, el2, hypervisor, lane and pin assignment (excluding the vendor modem and tuner sources and patch 0001), the commit messages, and the empty issue tracker show no plans, notes or measurements. The only related facts:
- "No video output" is listed as not working (`U:README.md:49-50`).
- The bootloader keeps EL2; the kernel starts at EL1; `el2_code` is reserved (`howto:593-597`). The repo says nothing about S2MPU; that this limits what Linux can do about it is my inference.
- `U:scripts/max77705-mailbox.py` (new to our notes) sends raw mailbox opcodes from userspace and prints the reply: `op 48 09 01 80 00 ff` Discover Identity, `op 48 09 04 81 01 ff` Enter DP, `op 30` PD source caps. Useful to experiment with DP Status (command 0x10) without rebuilding, e.g. to see whether the HPD bit comes back. It shares the mailbox with the kernel driver, so use it sparingly.

## 3. Changes after our patches

**None.** HEAD is still `2a2161de` (2026-12-21, last push 21:55Z). `patches/` was touched only by `4a737f7` (0001-0003) and `b27e3d1` (0004), both 2026-12-11. No other branches or releases. Nothing new to pull.

## 4. Modules

### p3s-cpif (modem, Shannon S5123)
- State: boots with stock firmware in about 2 s, stays online, answers version and network queries, restarts, comes up after reboot. **Nothing needing a SIM tested**: no registration, data, SMS or calls (`howto:493-497`, commit `de9d2cf`).
- Build: `make -C <src> O=<kbuild> ARCH=arm64 CROSS_COMPILE=... M=$PWD modules` (`README.md` of the module, lines 37-38). No DT node needed. Parameters `autoprobe`, `verbose`, `mem_map_on_cp` (default 1), `hw_rev` (default 0) (`p3s_main.c`). Cannot be unloaded once probed.
- Use: third-party [s21-modem](https://github.com/PhialsBasement/s21-modem) `src/` in `/opt/s21-modem`; `p3s-modem nv-copy` (mounts `efs` read-only, `blockdev --setro`, `noload`), then `p3s-modem.service`. Firmware is read from the `radio` partition. s21-modem itself claims data, VoLTE and SMS on one Telstra SIM, on a different (postmarketOS downstream) kernel (its README).
- Firmware match: board values come from `G998BXXSIHYK1` and the overlay for hardware revisions 0x16-0x20 (`p3s_board.c:6-11`). Our revision "22" is 0x16 if it is decimal, so in range. The source says the other overlays carry the same nodes. JHZC2 itself is **unverified**. Clock tables are hard-coded from the bootloader ECT (`p3s_board.c:170-188`).
- Our DT already reserves `cp_rmem@880000000` and `cp_rmem1@890000000` (`T:exynos2100-p3s.dts:335-350`).
- SError risk: the earlier crash was omnipha's **different** driver, `exynos-cpboot` (omnipha #252: SMC and `AP2CP_CFG` writes with the CP unpowered). Here both `ap2cp_cfg` writes (of 1) come after a `cal_cp_status() != 1` check (`modem_ctrl_s5000ap.c:431, 599`; seen by grep, the early return itself was not read). The grep shows no write of 0 to `ap2cp_cfg`, which was omnipha's second SError. Power-up aborts cleanly on timeouts (`p3s_cal_cp.c:204-296`). I did not audit the SMC path in `link_device.c:1977-2013`. Treat a panic as possible. Do not load it beside `exynos-cpboot` (arrives if we rebase to `c3f0fc2bf` or later).
- Priority for our goals: low.

### p3s-poweroff
- Why: the bootloader leaves WTSR and SMPL (restart on power loss) on, so every power-off reboots (`howto:556-558`). The module clears them, waits for the power key to be released, optionally writes the vendor off sequence. They run it with `off_seq=0` (`modprobe.d/p3s-poweroff.conf`).
- **We already have the equivalent; do not add it.** WTSR/SMPL cleared at `T:drivers/rtc/rtc-s2mps23-acpm.c:320-342`; off sequence, INFORM2 tag and PS_HOLD at `T:drivers/regulator/s2mps2x-acpm-regulator.c:323-475` (omnipha #244, in `4e96a5b7b`). Two differences: ours has no wait for key release (a first suspect if a long-press power-off comes back on), and ours programs the off sequence whenever the PMIC revision is non-zero, while they run `off_seq=0`.
- Both designs: plugging in power boots the phone; power-off with a charger attached restarts (`howto:559-563`).

### tbs5530
DVB USB tuner driver. Irrelevant to us.

### 0004 and UWB
Still leave 0004 out: the RTC is in our tree, the rest is UWB SPI. If UWB is ever wanted, take only the `spi-uwb` node and `p3s-uwb`. Their RTC kept time to about 1 s over 13 h off (commit `d14b1cb`).

## 5. Userspace that transfers to Arch

| Item | Their setting | Note for us |
|---|---|---|
| Cmdline | boot header `androidboot.selinux=permissive loop.max_part=7` or the stock one (`build-rescue.sh:141-155`) | Ignored if the kernel forces its cmdline, as ours does |
| Console getty | **mask `serial-getty@ttyGS0` and `getty@tty1`** (`build-rootfs.sh:240-245`) | We **enable** ttyGS0 with autologin (artifact 18). They saw PID 1 hang with no USB host. Our `/dev/console` is `tty0` (last `console=`), but ttyGS0 is still a printk console. A monitor on the port is exactly the no-host case. Unconfirmed on our system |
| Gadget address | wrapper disables the `enx*)` branch of `p3s-gadget-init` (`U:scripts/phone/p3s-gadget-start`) | Our copy has the branch (`T:p3s-rescue/initramfs/usr/sbin/p3s-gadget-init:100-108`) and our wrapper execs that script. In host mode a dock's `enx*` adapter gets 198.51.100.2 and no DHCP |
| zram | `min(ram/4, 4096)`, `lzo-rle`, priority 100 | Our kernel builds **lz4 only** (artifact 20): use `compression-algorithm = lz4` |
| sysctl | `vm.swappiness=100`, `vm.page-cluster=0`, plus hardening | `90-p3s-hardening.conf` copies over as is |
| journald | `SystemMaxUse=500M` | |
| Time | systemd-timesyncd; RTC sets time at boot (`RTC_HCTOSYS`) | We have the in-tree RTC |
| Network | NetworkManager; `unmanaged-devices=interface-name:ncm*;interface-name:rndis*;interface-name:usb*` (`build-rootfs.sh:156-159`) | Arch image uses networkd; same idea already applied |
| Network self-heal | restart NM after 300 s without gateway ping, reboot after 1800 s, at most once per 21600 s | Change the service name for networkd/iwd |
| Modules at boot | `overlay br_netfilter nf_tables veth tun wireguard zram s3c2410_wdt p3s_poweroff` | We lack BRIDGE, VETH, WIREGUARD (`.config`) if containers or VPN are ever wanted |
| Wi-Fi firmware | `brcm/brcmfmac4389-pcie.{bin,txt,clm_blob}` from `bcmdhd_sta.bin_c1`, `nvram.txt_ES40_semco_c1`, `bcmdhd_clm.blob` | Already working |
| BT firmware | `brcm/BCM.samsung,p3s.hcd`: strip the first 11 bytes if the file starts `4c fc 08` (`build-rescue.sh:96-107`); must be present 0.6 s into boot | Our manifest adds this file; check it was stripped, and that it is in the initramfs (BT_HCIUART is built in). Failure sign: `Patch command fc4c failed` |
| UWB firmware | `/lib/firmware/uwb/` | n/a |
| Frozen screen | something turns the DECON frame trigger off about 17 s into boot; they re-enable it from `/dev/mem` (`p3s-status-screen:73-95`, `howto:568-569`) | Our `simpledrm.c:928-964` already unmasks it, and omnipha's rootfs has a `p3s-decon-unmask` oneshot (`p3s-rescue/scripts/build-rootfs.sh:544-572`) we did not port. If niri or the console ever freezes, this is the first suspect: register 0x19f00030, clear bit 4, set bit 0 |
| Panel | backlight `s6e3had-backlight`, 0..2047, they use 160 and blank after 300 s, shift the page against OLED burn-in | Set the same kind of idle blanking and dimming in niri |
| Buttons | volume keys and power on evdev; codes 114/115/116 | |
| SSH | key only, `AllowGroups sudo` | Arch uses `wheel`; do not copy that line |
| Updates | apt unattended-upgrades | n/a on Arch |
| Status page | `p3s-status-screen run|once` on tty1, stdlib Python | `once` works over SSH on any distro; the service would fight niri for the display |

## 6. Restore, flashing, Knox

- Their phone: `G998BXXSIHYK1`, Android 15, One UI 7. "Do not update to One UI 8 first": it removes unlocking (`howto:55-57`, `62`). No statement about other builds or binary revisions, including JHZC2.
- Knox trips permanently (`howto:30`).
- Unlock: OEM unlocking in Android, then long-press Vol Up in download mode; afterwards boot Android once and confirm the toggle is on and greyed out (`howto:127-134`).
- Flash only `boot` and `userdata`. Never `EFS SEC_EFS CPEFS BOOTLOADER PARAM UP_PARAM RADIO` (`howto:35-36, 100-102`).
- Heimdall "Failed to receive reboot confirmation" is harmless (`howto:310`). Forced restart Vol Down + Power 7 s. Download mode from Linux: `systemctl reboot --reboot-argument=download`.
- Kernel update in place: `dd` to `by-partlabel/boot`, verify sha256, keep the old image (`howto:547-549`).
- **Restoring stock is "not exercised on this project"** (`howto:550-552`). No bricks or near-misses of the phone are reported.
- A powered-off phone always boots when power is applied. A phone with a dead screen: first-time setup over USB-C HDMI was not tested (`howto:74-81`).

## 7. Ranked actions for us

| # | Action | Evidence | Risk |
|---|---|---|---|
| 1 | Load `exynos2100-acpm-cpufreq` at every boot (`/etc/modules-load.d/`), check the three CPU zones show passive 70 / critical 110, and add an alarm if no cpufreq policy exists. Keep 70 C | `build-rootfs.sh:173`, `howto:629-631`, artifact 20 (nothing autoloads) | Low. Our thermal driver differs from theirs |
| 2 | Add a charge limit (port `p3s-charge-limit`, 75-80 %) before leaving the phone on power | section 1 | Medium: raw I2C writes to the charger. Verify bus and address, run `status` first |
| 3 | Mask `serial-getty@ttyGS0` in the image used with a monitor or dock, or first test a boot on the dock and `systemctl` responsiveness | `build-rootfs.sh:240-245` | Masking loses the USB serial console; keep SSH over Wi-Fi |
| 4 | Next kernel: `CONFIG_WATCHDOG=y`, `WATCHDOG_CORE`, `WATCHDOG_HANDLE_BOOT_ENABLED`, `S3C2410_WATCHDOG=m`; then the systemd 30s/80s settings | section 0, `kernel-config-unbound.sh:47-48` | Medium: never booted by us. Module form lets us load it by hand first. A false reset would loop if built in |
| 5 | If nothing enumerates after a charger-started boot, port `p3s-usbc-recover`; if a hub stays at 480 Mbit/s, `p3s-usb3-recover` (Genesys only) | section 2 | Medium: controller reset over I2C (`/dev/i2c-1` 0x25, check the bus); one xHCI error seen |
| 6 | For the monitor: 0001 sends VDMs only when the phone is **data host and power sink** (patch lines 194, 284), so a monitor powered by the phone never triggers it, whatever `dp_altmode` says. With a self-powered monitor: `echo 2 > /sys/module/max77705_typec/parameters/dp_altmode`, then plug. DP Status by hand: `max77705-mailbox.py op 48 0a 10 81 01 ff 01 00 00 00` (my derivation from patch lines 96, 125-134; **untested**) | artifact 12, section 2 | Mailbox race with the driver; script hard-codes `/dev/i2c-1` 0x25, so check the bus. No picture will come from any of this |
| 7 | Only if a wired dock is planned: add `USB_USBNET`, `USB_RTL8152`, `USB_NET_AX88179_178A` and remove the `enx*)` branch from `p3s-gadget-init` | section 0, `p3s-gadget-start` | Low. The initramfs ships its own copy of the script |
| 8 | Cooling: stand the phone on its edge; for sustained load add a heatsink and fan reaching the camera bump | `howto:598-637` | None |
| 9 | zram with lz4, `swappiness=100`, `page-cluster=0`, journald 500M | section 5 | None |
| 10 | Avoid: raising trip points; `p3s_poweroff` and 0004 (duplicates); `p3s_cpif` for now; expecting a hotplug, idle or DisplayPort fix from this repo | sections 1-4 | n/a |

## Could not access / not fully read
- Issues, pull requests: none exist. Discussions: disabled. Nothing to read.
- Vendor modem sources (`modules/p3s-cpif`, about 15k lines): only the README, build files, `p3s_main.c`, `p3s_cal_cp.c`, parts of `p3s_board.c`, and greps of the control and SMC paths. No line-by-line audit.
- `modules/tbs5530` C sources: not read (only README and Kbuild).
- `scripts/phone/p3s-uwb`: first 70 lines only.
- Photos in `docs/img`: not viewed. `status-page.svg`: temperature and CPU text fields only. `LICENSE`, `.gitignore` not reviewed beyond a glance.
- The one fork (`NileshChandekar/unboundsrv`) was not diffed; it was last pushed 2026-12-12, before upstream's later commits.
- Owner's other repos: listed by name and description; a GitHub code search for "p3s" under the owner returned only unboundsrv.
- s21-modem: README and file list only.
- The phone and the <build-host> build directory: not accessed, so section 0 is unconfirmed on the device.
