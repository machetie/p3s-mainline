#!/bin/sh
# start_splash/splash_text of the branch's init, sourced with stubs.
# usage: test_init.sh [init]
INIT=${1:-"$(dirname "$0")/../../src/wt-splash/p3s-rescue/initramfs/init"}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
P3S_INIT_SOURCE_ONLY=1
. "$INIT"
rc=0
t() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; rc=1; fi; }
printf 'console=tty0\n' > "$T/cmdline"
export P3S_CMDLINE="$T/cmdline"
cat > "$T/p3s-splash" <<'E'
#!/bin/sh
trap 'echo usr1 > "$0.got"; exit 0' USR1
: > "$0.up"
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do sleep 0.1; done
E
chmod +x "$T/p3s-splash"

P3S_SPLASH="$T/missing"; start_splash
t "missing file: no job, status 0" '[ $? = 0 ] && [ -z "$SPLASH_PID" ]'
printf 'junk' > "$T/bad"; chmod +x "$T/bad"; P3S_SPLASH="$T/bad"; start_splash
t "broken binary: status 0" '[ $? = 0 ]'
splash_text
t "text after a crash: status 0" '[ $? = 0 ] && [ -z "$SPLASH_PID" ]'
P3S_SPLASH="$T/p3s-splash"
RESCUE_SPLASH=0; start_splash; t "RESCUE_SPLASH=0" '[ -z "$SPLASH_PID" ]'; RESCUE_SPLASH=1
echo 'a p3s.nosplash b' > "$T/cmdline"; start_splash; t "p3s.nosplash" '[ -z "$SPLASH_PID" ]'
echo 'console=tty0' > "$T/cmdline"
start_splash
t "started without waiting" '[ -n "$SPLASH_PID" ] && kill -0 $SPLASH_PID'
sleep 0.3; pid=$SPLASH_PID; splash_text; wait $pid
t "USR1 delivered" '[ -f "$T/p3s-splash.got" ]'
sleep 5 & SPLASH_PID=$!; other=$!; splash_text
t "a reused pid is not signalled" 'kill -0 $other'; kill $other
t "started right after the mounts" 'grep -A1 "^mount -t tmpfs    tmpfs    /tmp" "$INIT" | grep -qx start_splash'
t "both switch_root failures call splash_text" '[ $(grep -c "try_switch_root || splash_text" "$INIT") = 2 ]'
exit $rc
