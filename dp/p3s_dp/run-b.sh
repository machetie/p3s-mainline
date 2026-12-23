#!/bin/sh
# Stage A then link training and the BIST picture; stops at the first failure.
# usage: /root/dp/run-b.sh [bist mode: 1080 (default), 720, 480]
D=/root/dp
MODE=${1:-1080}
STATE=/sys/kernel/debug/max77705-typec/state
O=$(sed -n 's/.*orient[ =:]*\([12]\).*/\1/p' $STATE | head -n 1)
[ -n "$O" ] || { echo "no orient in $STATE (monitor plugged in?)"; cat $STATE; exit 1; }
if [ -d /sys/module/p3s_dp ]; then
	echo "p3s_dp already loaded: rmmod p3s_dp first"
	exit 1
fi
insmod $D/p3s_dp.ko orient=$O sbu_sel=0 pn_inv=1 || exit 1
for c in recon clk gates link iso apb canary aux phy gpio dpcd edid train "bist $MODE"; do
	echo "=== $c"
	$D/stage.sh $c || { echo "STOPPED at: $c"; exit 1; }
done
cat /sys/kernel/debug/p3s_dp/status
