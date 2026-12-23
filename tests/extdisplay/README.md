# External display: on-device experiments (boot-v103-extdisp.img)

For the SM-G998B (`p3s`) only. Nothing here has been run on a phone. Expected observations come from reading
`src/wt-extdisp` (mainly `drivers/usb/typec/max77705_typec.c`); items marked **unconfirmed** could not be
established from source.

**No experiment here produces a picture through USB-C DisplayPort.** The kernel has no DisplayPort controller
driver. Experiment 3 only tests that the dock accepts DisplayPort alt mode.

## Before starting

- Keep `out/boot-v103.img` ready as the fallback. The extdisp image changes USB PHY bring-up, which also carries
  the rescue console and SSH. The two images' modules must not be mixed, although the release string is the same.
- Hold volume-down at the boot menu to stay in the rescue system. If it switches to the Arch rootfs, the rescue
  dropbear is stopped and SSH is not assured.
- Rescue address over the PC cable (NCM): phone `198.51.100.2`, PC `198.51.100.1`.
  `ssh -i keys/p3s_rescue_ed25519 root@198.51.100.2`
- Copy the script (the rescue system has no scp or sftp server):
  `ssh -i keys/p3s_rescue_ed25519 root@198.51.100.2 'cat > /tmp/collect.sh' < tests/extdisplay/collect.sh`
- Fetch a report:
  `ssh -i keys/p3s_rescue_ed25519 root@198.51.100.2 'cat /tmp/p3s-collect-*.txt' > report.txt`
- `/tmp` in the rescue system is RAM. A reboot or power-off loses the reports.
- Optional, for the driver state file (this mounts a filesystem, so the script does not do it):
  `mount -t debugfs none /sys/kernel/debug`

The phone has one USB-C port. In experiments 2 to 4 the PC cable is out, so SSH and `ttyGS0` are gone. Start the
script detached, swap the cable, wait, swap back, fetch:

    ssh -i keys/p3s_rescue_ed25519 root@198.51.100.2 'setsid sh /tmp/collect.sh -d 90 >/dev/null 2>&1 &'

The 90 s start when the command runs. Keep the device plugged in until they have passed (and about 10 s more),
then reconnect the PC. The report records sysfs as it was while the device was attached.

If SSH does not come back after reconnecting the PC, switching from host back to device failed, and the report in RAM
is lost on reboot. The kernel log is also on the phone screen (`console=tty0`), so read the `irq:` and `altmode:` lines
there before rebooting.

Run the experiments in this order. Stop at the first failure of 1 or 2; the later ones depend on them.

## 1. PC cable only (regression check for the USB PHY changes)

Boot with only the PC cable, then run `sh /tmp/collect.sh`.

Expected:
- First check that the right image booted: `/proc/version` names `aarch64-linux-gnu-gcc ... 14.2.0` (v103 was built
  with clang) and `/sys/module/max77705_typec/parameters/dp_altmode` exists. `uname -r` and the build stamp are the
  same in both images. Without these two, "SSH works" proves nothing.
- SSH works as with `boot-v103.img`.
- dmesg: `MAX77705 USB-C hw .. fw .., irq .., vbus regulator, orient_sw yes` and
  `probe: cc=sink ... dfp=0 ...` (or the same line with `irq:`). `cc=sink` means the phone is the power sink.
- `/sys/class/typec/port0/data_role`: `host [device]`; `power_role`: `source [sink]`;
  `port0-partner` exists.
- `/sys/class/usb_role/10e00000.usb-role-switch/role`: `device` (the name is **unconfirmed**).
- `/sys/class/udc/10e00000.usb/state`: `configured`. `current_speed`: `high-speed`, or `super-speed` with a
  USB 3 cable and port.
- cpufreq: `policy*` directories with `scaling_driver` set. Thermal: plausible temperatures (millidegrees).
- Repeat with the plug turned over. Both orientations must give SSH.

Failure means:
- No USB network or serial device on the PC: the dwc3 or USB 3 PHY change broke device mode. Fall back to
  `boot-v103.img`; the other experiments are pointless until fixed.
- Works in one orientation only: the orientation switch or SuperSpeed PHY re-init is wrong.
- No `port0`: the MAX77705 driver did not probe.

## 2. USB-C hub with a keyboard and a USB stick (USB host)

Use the detached run. Prefer a hub with no external power, so that the phone supplies VBUS.

Expected:
- dmesg: `irq: cc=source ...` (`dfp=1` is likely but **unconfirmed** without a PD contract), then xhci messages (`new USB bus registered`) and
  `usb 1-1: new high-speed USB device` (`new SuperSpeed USB device` for a USB 3 hub or stick).
- `data_role`: `[host] device`; `power_role`: `[source] sink`; usb_role: `host`.
- "USB devices" lists the hub, keyboard and stick. The stick's interface has `driver=usb-storage` (UAS is not
  built). A new `sd*` disk appears whose device path contains `usb` (internal UFS disks are also `sd*`; compare with
  the experiment 1 report). The keyboard appears under input devices with `driver=usbhid`.
- A USB 3 device reports `speed=5000`. Repeat with the plug turned over.

Failure means:
- No new `cc=` line: CC detection or the interrupt did not fire.
- Role is `host` but nothing enumerates: no VBUS (look for `VBUS on failed` or `no vbus-supply`; check whether
  the hub's LED lights) or the PHY is not working in host mode. Retry with a powered hub to separate the two.
- Only `speed=480` for a USB 3 device, or only in one orientation: SuperSpeed PHY problem.

## 3. Externally powered USB-C dock with a monitor (DP alt-mode entry)

**No picture is expected.** The only goal is that alt-mode entry succeeds.

The driver does this only when the phone is **power sink and data host**, so the dock must have its own power
supply. A passive USB-C to DisplayPort/HDMI adapter makes the phone the power source; then the driver sends
nothing and reports nothing (the source comment says the firmware does discovery itself, **unconfirmed**). That
result is inconclusive, not a failure.

A dock with USB devices is skipped by default. Set this first, as root (reset at reboot):

    echo 2 > /sys/module/max77705_typec/parameters/dp_altmode

Then start the detached run and plug in the dock.

Expected:
- dmesg: `irq: cc=sink ... dfp=1 ...`, about 3 s later `altmode: partner xxxx:xxxx` and
  `altmode: DisplayPort mode entered (modes xxxxxxxx, pin D)` (or `pin C`), with **no**
  `DP Configure failed` line before it.
- With debugfs mounted, `max77705-typec/state` has `altmode 7 dp_modes xxxxxxxx`.
- `data_role`: `[host] device`; `power_role`: `source [sink]`.

**There is no SVID `ff01` altmode in `/sys/class/typec`.** The driver sends the DisplayPort messages itself and
never registers a port or partner altmode, so no `port0-partner.0`, `svid` or `active` file appears. The script
lists such children if they exist; their absence is normal. It also adds no `/sys/class/drm` connector.

Failure means:

| Observation | Meaning |
|---|---|
| `dfp=0`, or no `altmode:` line at all | The dock did not give the phone the data host role, or the phone is power source |
| `USB devices present, DisplayPort entry skipped` | The parameter was not set to 2 |
| `no Discover Identity reply` (state 1) | VDMs do not get through the MAX77705 mailbox |
| `partner has no DisplayPort mode` (state 2) | The device does not offer SVID `ff01`, or the reply was misread |
| `Discover Modes failed` (state 3), `Enter Mode failed` (state 4) | The partner or firmware refused; the error number is in the line |
| `DP Configure failed`, or `pin -` | Not a success, although `altmode 7` is still set |

`dp_modes` keeps its old value after unplugging, so trust it only together with the current `altmode` number.
Pending work is not cancelled on unplug; reboot between attempts if results look stale.

## 4. DisplayLink adapter

Only old USB 2.0 chips (DL-1x0, DL-1x5) work with the in-tree `udl` driver. DL-3xxx and newer need the
out-of-tree `evdi` module and DisplayLinkManager, neither of which is in this image. The adapter needs USB host
(experiment 2), and with one USB-C port it also needs a USB-C OTG adapter or hub.

The rescue system has no udev, so load the module by hand before swapping cables:

    modprobe udl

(On the Arch rootfs udev should load it by itself; **unconfirmed**.) Then use the detached run.

Expected:
- The adapter is listed with `id=17e9:....`, its interface with `driver=udl`.
- dmesg: a `[drm] Initialized udl ...` line (exact text **unconfirmed**).
- A new `/sys/class/drm/cardN` and `cardN-VGA-1` (udl declares every output as VGA, also for DVI or HDMI
  adapters), with `status` `connected` and `modes` listing resolutions when a monitor is attached. The built-in
  framebuffer (simpledrm) already holds a card, so N is probably 1.
- A picture is not guaranteed: it depends on something drawing on that card. The text console may appear there
  (**unconfirmed**).

Failure means:
- Listed with `17e9` but no `driver=udl`: module not loaded, or a newer chip that udl does not support.
- Card exists, `status` is `disconnected`: EDID was not read; check the monitor and cable.
- Not listed at all: go back to experiment 2.
