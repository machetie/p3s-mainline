#!/bin/sh
# Read-only USB-C / external-display diagnostics for the p3s (SM-G998B).
# Runs under busybox sh (rescue initramfs) and on the Arch rootfs.
# The only file it writes is its own output file. It changes no kernel setting.
#
# Usage: sh collect.sh [-d SECONDS] [-t] [-o FILE]
#   -d SECONDS  wait before collecting (to unplug the PC and plug a dock)
#   -t          also read the isp/npu/cp thermal zones (see below)
#   -o FILE     output file (default /tmp/p3s-collect-YYYYmmdd-HHMMSS.txt)
#
# Detached, so that losing SSH does not stop it:
#   setsid sh collect.sh -d 60 >/dev/null 2>&1 &
#
# -t: the first temperature read of those zones makes the driver send
# tz_control(enable) to the firmware, so they are skipped by default.

delay=0
all_zones=0
out=

while [ $# -gt 0 ]; do
    case "$1" in
        -d) delay=${2:?"-d needs seconds"}; shift 2 ;;
        -t) all_zones=1; shift ;;
        -o) out=${2:?"-o needs a file name"}; shift 2 ;;
        *) echo "usage: sh collect.sh [-d SECONDS] [-t] [-o FILE]" >&2; exit 2 ;;
    esac
done

[ "$delay" -gt 0 ] && sleep "$delay"
[ -n "$out" ] || out=/tmp/p3s-collect-$(date +%Y%m%d-%H%M%S).txt

section() { printf '\n===== %s =====\n' "$*"; }

# One "path: value" line per readable file.
show() {
    for _f in "$@"; do
        [ -f "$_f" ] && [ -r "$_f" ] || continue
        _v=$(cat "$_f" 2>&1)
        printf '%s: %s\n' "$_f" "$_v"
    done
}

collect() {
    section "kernel"
    uname -a
    show /proc/version /proc/cmdline /proc/uptime

    section "dmesg (filtered)"
    dmesg 2>&1 | grep -iE 'typec|max77705|usbdrd|dwc3|xhci|displayport|altmode|udl|evdi|drm|usb [0-9]|usbcore|usb-storage|hub [0-9]|gadget|udc|vbus|role switch|orientation'

    section "dmesg (last 60 lines, unfiltered)"
    dmesg 2>&1 | tail -n 60

    section "max77705_typec parameters"
    show /sys/module/max77705_typec/parameters/*

    section "/sys/class/typec"
    for p in /sys/class/typec/*; do
        [ -e "$p" ] || continue
        echo "--- ${p##*/}"
        show "$p/data_role" "$p/power_role" "$p/port_type" "$p/power_operation_mode" \
             "$p/vconn_source" "$p/orientation" "$p/accessory_mode" \
             "$p/supports_usb_power_delivery" "$p/svid" "$p/mode" "$p/active" \
             "$p/vdo" "$p/description"
        # Partner and alternate-mode children, if any driver registered them.
        for c in "$p"/*-partner "$p"/*-partner/*.[0-9]* "$p"/port[0-9]*.[0-9]*; do
            [ -d "$c" ] || continue
            echo "child ${c}"
            show "$c/svid" "$c/mode" "$c/active" "$c/vdo" "$c/accessory_mode" \
                 "$c/supports_usb_power_delivery"
        done
    done

    section "/sys/class/usb_role"
    for r in /sys/class/usb_role/*; do
        [ -e "$r" ] && show "$r/role"
    done

    section "gadget (udc)"
    for u in /sys/class/udc/*; do
        [ -e "$u" ] && show "$u/state" "$u/current_speed" "$u/maximum_speed" "$u/function"
    done
    ip addr 2>&1

    section "USB devices"
    for d in /sys/bus/usb/devices/*; do
        [ -e "$d" ] || continue
        n=${d##*/}
        case "$n" in
            *:*)
                drv=none
                [ -e "$d/driver" ] && drv=$(basename "$(readlink -f "$d/driver")")
                echo "  if $n class=$(cat "$d/bInterfaceClass" 2>/dev/null) driver=$drv"
                ;;
            *)
                echo "$n id=$(cat "$d/idVendor" 2>/dev/null):$(cat "$d/idProduct" 2>/dev/null)" \
                     "speed=$(cat "$d/speed" 2>/dev/null) class=$(cat "$d/bDeviceClass" 2>/dev/null)" \
                     "maker=\"$(cat "$d/manufacturer" 2>/dev/null)\" product=\"$(cat "$d/product" 2>/dev/null)\""
                ;;
        esac
    done

    section "input and block devices"
    for i in /sys/class/input/input*; do
        [ -e "$i" ] && show "$i/name"
    done
    cat /proc/partitions 2>&1 | grep -E 'major|sd[a-z]'
    # A USB disk has "usb" in its device path; the internal UFS disks (also sd*) do not.
    for s in /sys/block/sd*; do
        [ -e "$s/device" ] && echo "${s##*/} -> $(readlink -f "$s/device")"
    done

    section "/sys/class/drm"
    ls /sys/class/drm 2>&1
    for c in /sys/class/drm/card*; do
        [ -e "$c" ] || continue
        echo "--- ${c##*/}"
        show "$c/status" "$c/enabled" "$c/modes" "$c/device/uevent"
    done

    section "modules"
    cat /proc/modules 2>&1

    section "debugfs (only what is already mounted and readable)"
    show /sys/kernel/debug/max77705-typec/state /sys/kernel/debug/usb/devices
    [ -r /sys/kernel/debug/max77705-typec/state ] || echo "max77705-typec/state not readable"

    section "cpufreq"
    for p in /sys/devices/system/cpu/cpufreq/policy*; do
        [ -e "$p" ] || continue
        show "$p/related_cpus" "$p/scaling_driver" "$p/scaling_governor" \
             "$p/scaling_cur_freq" "$p/scaling_min_freq" "$p/scaling_max_freq" \
             "$p/cpuinfo_max_freq"
    done

    section "thermal"
    for z in /sys/class/thermal/thermal_zone*; do
        [ -e "$z" ] || continue
        t=$(cat "$z/type" 2>/dev/null)
        case "$t" in
            isp*|npu*|cp-*)
                if [ "$all_zones" -ne 1 ]; then
                    echo "${z##*/} $t skipped (use -t)"
                    continue
                fi
                ;;
        esac
        echo "${z##*/} $t temp=$(cat "$z/temp" 2>&1)"
    done
}

collect > "$out" 2>&1 || :
echo "$out"
