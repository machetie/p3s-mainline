# p3s charge limit (disabled by default, never run on the phone)

Caps charging at about 75-80 % on an always-plugged phone. Ported from unboundsrv (GPL-2.0).

The kernel (`max77705_charger.c`) has no charge-control limit and `constant_charge_voltage` is
read-only, so the script writes charger registers 0xBB/0xBD with raw I2C while the driver is bound.
Read `p3s-charge-limit` before using it. Needs python3 on the phone.

## Install and check (writes nothing to hardware)

From this directory on the laptop:

    scp p3s-charge-limit p3s-charge-limit.default p3s-charge-limit.service root@PHONE:/tmp/

On the phone, as root:

    install -m755 /tmp/p3s-charge-limit /usr/local/sbin/p3s-charge-limit
    install -m644 /tmp/p3s-charge-limit.default /etc/default/p3s-charge-limit
    install -m644 /tmp/p3s-charge-limit.service /etc/systemd/system/p3s-charge-limit.service
    systemctl daemon-reload
    p3s-charge-limit status
    ls -l /sys/class/power_supply/max77705-charger/device    # second opinion on N-0069

## Enable (only if status looks right)

Put the two values `status` printed into `/etc/default/p3s-charge-limit`, for example
`I2C_BUS=1` and `I2C_ADDR=0x69` (the bus number here is an example, not verified). Then:

    p3s-charge-limit status          # must say "matches"
    systemctl start p3s-charge-limit
    journalctl -u p3s-charge-limit -f
    p3s-charge-limit status          # float=4150mV once capacity >= 80
    systemctl enable p3s-charge-limit   # only after watching it

## Undo

    systemctl disable --now p3s-charge-limit    # ExecStopPost restores full voltage and input limit
    p3s-charge-limit status                     # float equals max, drain=off

A reboot also restores the full float voltage (the driver rewrites it at probe). To remove:

    rm /etc/systemd/system/p3s-charge-limit.service /usr/local/sbin/p3s-charge-limit /etc/default/p3s-charge-limit
    systemctl daemon-reload

## Boot time (2026-12-23)
`wpa_supplicant@wlan0` was enabled in `multi-user.target`; it is `Before=network.target` and requires the wlan0
device, which only exists after `p3s-pcie.service`, which is ordered after sshd, which is after `network.target`.
Result: a 90 s device timeout on every boot. Fixed on the phone with `systemctl disable wpa_supplicant@wlan0`
(`p3s-pcie.service` already starts it in `ExecStartPost`). `p3s-bt-rebind.service` disabled too: from merged7a the
Bluetooth firmware is built in and hci0 comes up by itself.
