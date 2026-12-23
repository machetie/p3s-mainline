#!/bin/sh
# Run one p3s_dp command on the phone with journaling and health checks.
# usage: /root/dp/stage.sh <cmd> [hex args]
#   stage A: recon clk gates link iso apb canary aux phy gpio dpcd sweep edid
#   stage B: train, bist [1080|720|480] [type], bistoff, dpcdrd <addr> <len>
#   scanout: recon2, decon bg [rrggbb] [khz], decon fb [win ch fmt khz],
#            decon fbat <base> <w> <h> <stride> [win ch fmt khz], decon ram [w h],
#            decon flip <base>, decon stat, decon off
#            (hex arguments; needs train, bistoff)
#   restore
# Exit status is that of the command.
C="$*"
N=$1
J=/root/dp/journal.txt
T=$(cat /sys/class/thermal/thermal_zone[1-4]/temp | sort -n | tail -1)
[ "$T" -ge 90000 ] && { echo "too hot: $T"; exit 1; }
echo "$(date -u +%FT%T) BEFORE $C temp=$T" >> $J
sync
echo "$C" > /sys/kernel/debug/p3s_dp/cmd
rc=$?
echo "$(date -u +%FT%T) AFTER $C rc=$rc ilitek=$(ls /dev/input/by-id 2>/dev/null | grep -c ILITEK) wlan=$(cat /sys/class/net/wlan0/operstate) $(grep altmode /sys/kernel/debug/max77705-typec/state)" >> $J
sync
dmesg | grep p3s_dp | sed -n "/cmd $N: start/h;/cmd $N: start/!H;\${x;p}" | tail -n 400
tail -1 $J
exit $rc
