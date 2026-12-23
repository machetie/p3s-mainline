#!/bin/sh
# Run on the phone as root. Copies files and backs up what it replaces.
# Enables and starts nothing.
set -eu
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }

niri validate -c "$src/config.kdl"

backup=/root/desktop-backup-$(date +%Y%m%d-%H%M%S)-$$
mkdir "$backup"

put() { # source mode destination
	if [ -e "$3" ] || [ -L "$3" ]; then
		mkdir -p "$backup$(dirname "$3")"
		cp -a "$3" "$backup$3"
	else
		echo "$3" >>"$backup/new-files"
	fi
	install -D -m "$2" "$src/$1" "$3"
	echo "installed $3"
}

put p3s-osk 0755 /usr/local/bin/p3s-osk
put 99-p3s-monitor-touch.rules 0644 /etc/udev/rules.d/99-p3s-monitor-touch.rules
put niri-p3s.service 0644 /etc/systemd/system/niri-p3s.service
# last: a running niri reloads the config as soon as it changes
put config.kdl 0644 /root/.config/niri/config.kdl

udevadm control --reload
systemctl daemon-reload
echo "backup: $backup"
