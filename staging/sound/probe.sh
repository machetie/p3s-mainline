#!/bin/sh
# Read-only probes to choose an audio route. Run as root on the phone.
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/0}"
run() { echo "== $*"; sh -c "$*" 2>&1 || echo "(exit $?)"; }
run 'uname -r'
run 'zcat /proc/config.gz | grep -E "^(# )?CONFIG_(SND_USB_AUDIO|BT|BT_HCIUART_BCM|DRM_SIMPLEDRM)[= ]"'
run 'pacman -Q pipewire pipewire-audio pipewire-pulse wireplumber rtkit libpulse alsa-utils usbutils bluez bluez-utils'
run 'systemctl --user status pipewire.socket pipewire.service pipewire-pulse.socket wireplumber.service --no-pager'
run 'ls -l /run/user/0/pulse/'
run 'pactl info'
run 'pactl list short sinks'
run 'cat /proc/asound/cards; aplay -l'
run 'lsusb -t'
run 'lsusb -v 2>/dev/null | grep -E "^Bus|bInterfaceClass +1 Audio"'
run 'ls /sys/class/bluetooth'
run 'rfkill list'
run 'ls -l /usr/lib/firmware/brcm/BCM.samsung,p3s.hcd*'
run 'dmesg | grep -iE "bluetooth|hci0|BCM4389|snd-usb|usb audio"'
run 'command -v bluetoothctl && systemctl is-active bluetooth && timeout 5 bluetoothctl show'
run 'tr "\0" "\n" </proc/$(pidof deniald)/environ | grep -E "^(XDG_RUNTIME_DIR|PULSE_)"'
