# p3s desktop staging (niri)

Files: `config.kdl`, `niri-p3s.service`, `p3s-osk`, `99-p3s-monitor-touch.rules`, `install.sh`.

## Touch mapping: what niri 26.04 can do
niri cannot map two touchscreens to two outputs. There is one `touch { map-to-output }` for all of them:
- wiki, Configuration: Input: "there's no way to configure specific devices individually (but that is planned)"
  https://github.com/YaLTeR/niri/wiki/Configuration:-Input
- v26.04 `src/input/backend_ext.rs`: `output()` for libinput devices returns `None` (FIXME)
- v26.04 `src/niri.rs` `output_for_touch`: the mapped output, else the first output (not the union)

Workaround used: map touch to the phone, and give only the ILITEK device a udev
`LIBINPUT_CALIBRATION_MATRIX` that moves its coordinates onto the monitor's rectangle.
niri keeps the udev matrix when `touch { calibration-matrix }` is unset
(`src/input/mod.rs` lines 4954-4958) and does not clamp; libinput 1.30.0
(`evdev.c`, `evdev_transform_absolute`) does not clamp either
(1.30.0 source read; the phone's libinput version was not checked). **Not tested on hardware.**

Matrix for output widths/heights in logical pixels, phone at (0,0), monitor at (X,Y):
`a=Wm/Wp  b=0  c=X/Wp  d=0  e=Hm/Hp  f=Y/Hp` (here Wp=480 Hp=1067 Wm=1920 Hm=1080 X=480 Y=0).

## Install (on the phone, as root)
From the laptop (replace `<phone>`; the lead runs this):

    scp -r /home/<user>/Documents/s21Ultra/staging/desktop root@<phone>:/root/desktop

Then on the phone:

    sh /root/desktop/install.sh

It validates the config, backs up replaced files to `/root/desktop-backup-*`, and enables and starts
nothing. A running niri reloads the new config immediately (`p3s-osk` and `foot` spawn only at start).

## Test
Stop the hand-started unit first: it has the same name, and a transient unit shadows the file.

    systemctl stop niri-p3s.service
    systemctl reset-failed niri-p3s.service 2>/dev/null
    systemctl daemon-reload
    systemctl cat niri-p3s.service p3s-gpu-init.service   # first must be /etc/systemd/system/...
    systemctl start niri-p3s.service                      # also runs p3s-gpu-init (Requires=)
    journalctl -u niri-p3s -b -f

(Logs now go to the journal, not `/root/gfx/niri.log`.)

In a foot window inside niri:

    pacman -Q libinput niri squeekboard
    locale                      # LANG=C.UTF-8, no foot warning
    niri msg outputs            # phone 480x1067 at 0,0; note the monitor's real name
    p3s-osk show                # manual keyboard; p3s-osk hide
    gsettings get org.gnome.desktop.a11y.applications screen-keyboard-enabled   # true

Monitor: plug it in, check the connector is `DP-1` (else edit `output "DP-1"`; niri reloads on save),
and that it shows 1920x1080, scale 1, position 480,0. Replug once after install so udev applies the rule:

    udevadm info /dev/input/eventN | grep -E 'ID_VENDOR_ID|CALIBRATION'
    libinput list-devices | grep -A12 ILITEK     # if libinput-tools is installed

Touch all four corners of both screens.

Enable at boot, only after the above works:

    systemctl enable niri-p3s.service

## Roll back
Console again:

    systemctl disable --now niri-p3s.service
    systemctl start getty@tty1.service

Undo the install (set B to the backup directory of the FIRST install):

    B=/root/desktop-backup-YYYYmmdd-HHMMSS-PID
    [ -f $B/new-files ] && xargs rm -f < $B/new-files
    [ -d $B/root ] && cp -a $B/root/. /root/
    [ -d $B/etc ] && cp -a $B/etc/. /etc/
    [ -d $B/usr ] && cp -a $B/usr/. /usr/
    systemctl daemon-reload && udevadm control --reload

## Fallback if the matrix does not work
Switch the single mapping while running (only the chosen screen's touch is then correct).
First remove the rule (`rm /etc/udev/rules.d/99-p3s-monitor-touch.rules; udevadm control --reload`, replug), then:

    sed -i 's/map-to-output ".*"/map-to-output "DP-1"/' /root/.config/niri/config.kdl       # monitor
    sed -i 's/map-to-output ".*"/map-to-output "Unknown-1"/' /root/.config/niri/config.kdl  # phone

niri reloads by itself.

## Untested or uncertain
Checked here: `niri validate` (laptop, niri 26.04), `sh -n`, `udevadm verify`. `systemd-analyze verify`
reports only the two things absent on the laptop (`p3s-gpu-init.service`, `mesa-g78-env`). Nothing ran on the phone.

- Per-device touch matrix, including the 1067 logical height rounding and whether the ILITEK reports as a touchscreen.
- Monitor connector name, mode and whether it lights up at all.
- Changing either output's scale, position or rotation breaks monitor touch until the matrix is recomputed.
- With the monitor unplugged nothing else changes; a second ILITEK interface (pen/mouse) is not handled.
- Why squeekboard was invisible is inferred from its source (current main; the phone has its packaged version):
  `screen-keyboard-enabled=false` counts as "physical keyboard present". Not confirmed on the phone. It also
  needs the focused app to use text-input, and it picks its own output (may appear on the monitor).
  Alternative if it stays hidden: `wvkbd` (always visible; not in the official repos, build from source).
- Volume keys as keyboard show/hide: unknown whether the phone's keys reach libinput.
- Power key: niri's default is suspend; suspend is untested on this kernel. Avoid pressing it, or decide on a policy.
- Unit: `User=root` was added to the measured `systemd-run` properties (ensures a PAM/logind session).
- Boot: `Conflicts=getty@tty1.service` against an enabled getty at boot is the usual display-manager pattern but
  unverified here. If `p3s-gpu-init` fails, niri does not start and tty1 may have no getty; recover over ssh.
  `p3s-gpu-init.service` had deliberately not been enabled pending a render test; `Requires=` runs it.
- `LANG=C.UTF-8` is set for the niri session only; `/etc/locale.conf` (LANG=C in the rootfs tarball) is unchanged.
- `p3s-gpu-init.service` on the phone was assumed to match `build/rootfs-v2/overlay`.
