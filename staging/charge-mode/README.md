# p3s charging mode

With the USB cable in, a power-off restarts the phone. On such a boot this holds before the
desktop session and shows the battery. Power key: continue to the desktop. Unplug for 5 s:
power off. Any error ends in a normal boot.

The screen goes dark after 10 s; touch it to show it again.

## Install (on the phone, as root, from this directory)

    install -m755 p3s-charge-mode /usr/local/bin/p3s-charge-mode
    install -m644 p3s-charge-mode.service /etc/systemd/system/
    install -Dm644 p3s-niri-pre-charge-mode.conf \
        /etc/systemd/system/p3s-niri-pre.service.d/charge-mode.conf
    systemctl daemon-reload

Try it first: `p3s-charge-mode --check` prints the decision only; `p3s-charge-mode --demo 30`
shows the screen (stop the desktop first) and never powers off.

## Disable

    touch /etc/p3s-no-charge-mode

## Leave it over ssh

    systemctl stop p3s-charge-mode

## Uninstall

    rm /etc/systemd/system/p3s-niri-pre.service.d/charge-mode.conf
    rm /etc/systemd/system/p3s-charge-mode.service /usr/local/bin/p3s-charge-mode
    systemctl daemon-reload

## Test (on the laptop)

    PYTHONDONTWRITEBYTECODE=1 python3 -m unittest
