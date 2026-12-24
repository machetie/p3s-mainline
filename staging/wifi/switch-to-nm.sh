#!/bin/bash
# Hand wlan0 from networkd + wpa_supplicant@wlan0 to NetworkManager; undo on failure.
# usage: switch-to-nm.sh DIR-WITH-CONF-FILES
set -u
D=$1; B=/root/wifi.before-nm; N=/etc/systemd/network/25-wlan.network; U=/etc/systemd/system/p3s-pcie.service.d/10-wifi.conf
C=/etc/NetworkManager/system-connections/p3s-wifi.nmconnection
mkdir -p -m700 $B; cp -an $N $U $B/
undo() { echo "UNDO: $1"; systemctl stop NetworkManager; systemctl mask NetworkManager.service; cp -a $B/25-wlan.network $N; cp -a $B/10-wifi.conf $U; systemctl daemon-reload; networkctl reload; systemctl stop wpa_supplicant; systemctl restart wpa_supplicant@wlan0; exit 1; }
install -m644 $D/90-p3s.conf /etc/NetworkManager/conf.d/90-p3s.conf || exit 1
python3 - $C <<'P' || exit 1
import os, re, sys
t = open("/etc/wpa_supplicant/wpa_supplicant-wlan0.conf").read()
ssid = re.search(r'^\s*ssid="(.*)"\s*$', t, re.M).group(1)
psk = re.search(r'^\s*psk=(.*?)\s*$', t, re.M).group(1)
if psk.startswith('"'):
    psk = psk[1:-1]
psk = psk.replace("\\", "\\\\").replace(" ", "\\s")
fd = os.open(sys.argv[1], os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
os.write(fd, f"[connection]\nid={ssid}\ntype=wifi\ninterface-name=wlan0\n\n[wifi]\nmode=infrastructure\nssid={ssid}\n\n[wifi-security]\nkey-mgmt=wpa-psk\npsk={psk}\n\n[ipv4]\nmethod=auto\n\n[ipv6]\nmethod=auto\n".encode())
P
systemctl stop wpa_supplicant@wlan0
rm $N; install -m644 $D/p3s-pcie-10-wifi.conf $U
systemctl unmask NetworkManager.service; systemctl daemon-reload; networkctl reload
systemctl start NetworkManager || undo "NetworkManager did not start"
for i in $(seq 40); do
  if [ "$(nmcli -t -f GENERAL.STATE device show wlan0 2>/dev/null | cut -d: -f2 | cut -d' ' -f1)" = 100 ]; then
    curl -s -m 4 -o /dev/null --interface wlan0 https://archlinux.org && { echo "OK after ${i} s"; exit 0; }
  fi; sleep 1
done
undo "no connection in 40 s"
