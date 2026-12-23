# 63. Thermal policy for p3s

Nothing was run on the phone, nothing flashed, no boot image built. Labels: **[V]** read or run here,
**[I]** inferred, **[A]** assumed. Line numbers are at `typec-water` `07f5db54a` (merged5).

## 0. Read this first: merged5 already has a throttling policy on paper

The task said there is none. The source and the built DTB say otherwise:

- [V] `exynos2100.dtsi:1598-1702`: big/mid/little zones with passive 70 C (hyst 2), `hot` 95, critical 110, and
  cooling maps with `THERMAL_NO_LIMIT` to cpu7, cpu4-6, cpu0-3. `#cooling-cells` on all CPUs: `:1588-1595`.
- [V] `exynos2100-p3s.dts:826-903`: CPU zones add a `hot` 115 trip; `gpu-thermal` has passive 85 (states 0-2) and
  95 (2-max). GPU `#cooling-cells`: `exynos2100.dtsi:1486`.
- [V] merged5 `.config`: `THERMAL`, `THERMAL_OF`, `CPU_THERMAL`, `CPU_FREQ_THERMAL`, `DEVFREQ_THERMAL`,
  `THERMAL_GOV_STEP_WISE` (default), `EXYNOS_ACPM_THERMAL` all `y`. `POWER_ALLOCATOR` not set, `ENERGY_MODEL` not set.
- [V] `exynos2100-acpm-cpufreq.c` sets `CPUFREQ_IS_COOLING_DEV`, but is **`=m`**: no module, no CPU cooling device
  (artifact 15). panfrost registers devfreq cooling (`panfrost_devfreq.c:217`).
- [V] TMU driver `drivers/thermal/samsung/exynos_acpm_tmu.c`: `.get_temp` only, 1 C steps. No interrupt, no
  `set_trips`, no `.hot`. Trips work by polling alone (CPU 50 ms passive / 1000 ms; GPU 250 / 1000).

**So why 90-91 C (and earlier 110 C)? Not established.** Candidates [I]: (a) cpufreq module not loaded or cooling
devices not bound; (b) CPUs were throttled to the floor and the heat came from elsewhere (MIF/INT left at boot
rates, artifact 59; charging; panel); (c) step_wise moves only one state per temperature change and can sit on a
partial cap; (d) the 110 C event predates this config. The patch only addresses (c): a zone already hot when
throttling starts, or heating faster than the poll, gets a floor of state 5 or 10 at once instead of state 1.
**Check (a) before anything else** (section 6, step 1). The daemon depends on the same `=m` cpufreq module: without
it there are no policy directories, so only its warnings and the 95 C unit stop work.

## 1. Vendor values

| Item | Value | Status |
|---|---|---|
| Stock DT BIG trips | 20 and 60 active (hyst 5, 2), **70 passive (control, hyst 5)**, 95, 100, 105, 110, 115 hot (hyst 5) | [V] `scratchpad/st/s.dts:19869` on; MID's first trip seen, rest per artifact 59 |
| Stock DT LITTLE | 20, 76, 81, 86, 91, 96, 101, 115; hyst 5 | [V] `s.dts:20019` on |
| Stock DT G3D | 20, 65, **70 passive**, 95, 100, 105 (then 110, 115); hyst 5, at 65 it is 2 | [V] `s.dts` up to 105, rest per artifact 59 |
| Stock DT polling | 0 / 0 (vendor TMU uses interrupts) | [V] `s.dts`, BIG/MID |
| Run-time overwrite | without PI control, `exynos_tmu_v2.c:2300-2345` sets each trip and its max frequency (and hotplug) from ECT `BLOCK_AP_THERMAL` | [V] read from Flop `dc17ad08a8` (`scratchpad/vendor-tmu/`); the PI path not re-read |
| **Effective stock throttle temperatures** | **unknown**: ECT at `0x90000000` has not been dumped or parsed | not established |
| FlopKernel offsets (-10 BIG/MID, -8 LITTLE, -13 G3D) | Flop only, not stock | [V] `exynos_tmu_v2.c:783-786` |

The DT numbers are placeholders [I]; nothing below claims to match what One UI did.

## 2. Policy

### DT patch (`patches/thermal-policy/`)

| Temp | Action | Against vendor DT |
|---|---|---|
| 70 | CPU: 0-max, one state per observed 1 C rise (as merged5); GPU 0-1 (to 110.5 MHz) | same as the BIG/MID control trip and G3D passive; vendor LITTLE's first working trip is 76, we start earlier (phone held in the hand) |
| 80 | floor: prime/mid state 5 (1600 MHz), little state 4 (1800); GPU 110.5-94.7 | no vendor DT equivalent (LITTLE 81 is nearest) |
| 90 | floor: prime/mid state 10 (1100 MHz), little state 9 (1300); GPU 94.7-82.9 | below vendor's 95 |
| 95 / 115 `hot` | unchanged, inert (no `.hot` op) | vendor 115 hot |
| 110 critical | unchanged, shutdown | vendor DT goes to 115 |

- All three tiers are `passive`: step_wise skips `hot` trips, so "hot at 90" had to be a passive trip.
- Lower bounds are floors: crossing 80 or 90 jumps there at once instead of waiting for enough temperature rises.
  Above that it moves one state per observed change. All CPU upper bounds are `max`, so the floor frequency is
  reachable from the first tier, as in merged5: the patch is never more permissive than what runs now [I, from
  `gov_step_wise.c` `get_target_state`].
- Hysteresis 5 C, as vendor. Releases at 65, 75, 85.
- Polling 250 ms passive, 2000 ms idle. A 1 C sensor does not need 50 ms. 2000 ms is a judgement [A]: a heat ramp
  from a cold idle is seen up to 2 s late; critical is 40 C above the first trip.
- States, from `cpufreq_cooling.c:400-419` (ascending table: index = max - state): prime/mid 0..16
  (2080000 ... 533000), little 0..18 (2210000 ... 400000). The core rejects `upper > max_state` (`thermal_core.c:780`),
  so the CPU maps use `THERMAL_NO_LIMIT`. GPU has 4 OPPs (`exynos2100.dtsi:211-233`), states 0..3; the whole GPU
  range is 130 to 82.9 MHz at a fixed 800 mV, so its effect is small [I].
- p3s redefines the CPU zones' polling delays, so both files change.
- No config fragment: nothing is missing.

### Daemon (`staging/thermal/p3s-thermal`)

Uses the hottest of the four SoC zones. Cap = highest available frequency at or below the percentage.

| Level, entered at | policy7 | policy4 | policy0 |
|---|---|---|---|
| 0 | untouched | untouched | untouched |
| 1, 70 C | 75 % (1500) | max | max |
| 2, 75 C | 65 % (1300) | 75 % (1500) | max |
| 3, 80 C | 50 % (1000) | 60 % (1200) | 75 % (1600) |
| 4, 85 C | 40 % (800) | 45 % (900) | 60 % (1300) |
| 5, 90 C | lowest (533) | lowest (533) | lowest (400) |
| 95 C | level 5, plus `systemctl --no-block stop $STOP_UNITS`, once per excursion | | |

- Up at once; down one level per poll, only 5 C below the level's entry. Units are never restarted.
- Poll 5 s above 60 C or while capped, else 15 s. Up to 15 s late from cold idle; the kernel trips cover that.
- A zone that stops reading blocks stepping down; with no readable zone the level is held. A zone that never read
  is logged once and ignored. A permanently failing zone therefore keeps the caps until restart.
- Restore (exit trap, and `ExecStopPost=... --restore` for a killed daemon) writes the highest available
  frequency, not a saved value: `scaling_max_freq` reads back combined with the kernel's cap. A manual cap set
  before the daemon acted on that policy is lost on restore.
- The GPU is not touched by the daemon.
- **`STOP_UNITS` is empty by default**, so the 95 C step only logs until the lead sets it. A `pacman` run started
  from a shell is not a unit and is not stopped.

## 3. Checks run

- [V] `make W=1 exynos/exynos2100-p3s.dtb exynos/exynos2100-p3s-hs.dtb`, merged5 config, base and patched in
  separate `O=` dirs (`build/thermal-dtb/{base,new}` on <build-host>): rc=0, 4 warnings each, identical (pre-existing
  `unit_address_vs_reg`, `interrupt_map`).
- [V] Decompiled patched `-hs` DTB: polling 250/2000 in all four zones, three passive tiers, ranges as tabled.
- Whether the patch applies to the merged6 tree was not checked.
- [V] `checkpatch.pl` on the diff: 0 errors, 0 warnings. `git apply --check` on the laptop's `wt-water`: applies.
- **Not run:** `dtbs_check` (no `dtschema` on <build-host> or the laptop), anything on hardware.
- [V] Daemon against a fake sysfs tree: `scratchpad/thermal-test/run.sh`, under `bash --posix` (no `dash` or
  `busybox` here; `sh -n` passes). `shellcheck` not available. `systemd-analyze verify` only reported that the
  binary is not installed on the laptop.

## 4. Test output
```
shell: bash --posix
### dry run
== 45 C
   level 0, poll every 15 s
== 65 C
   level 0, poll every 5 s
== 71 C
p3s-thermal: 71 C: level 1
p3s-thermal: would set policy7 scaling_max_freq=1500000
   level 1, poll every 5 s
== 76 C
p3s-thermal: 76 C: level 2
p3s-thermal: would set policy7 scaling_max_freq=1300000
p3s-thermal: would set policy4 scaling_max_freq=1500000
   level 2, poll every 5 s
== 82 C
p3s-thermal: 82 C: level 3
p3s-thermal: would set policy7 scaling_max_freq=1000000
p3s-thermal: would set policy4 scaling_max_freq=1200000
p3s-thermal: would set policy0 scaling_max_freq=1600000
   level 3, poll every 5 s
== 87 C
p3s-thermal: 87 C: level 4
p3s-thermal: would set policy7 scaling_max_freq=800000
p3s-thermal: would set policy4 scaling_max_freq=900000
p3s-thermal: would set policy0 scaling_max_freq=1300000
   level 4, poll every 5 s
== 92 C
p3s-thermal: 92 C: level 5
p3s-thermal: would set policy7 scaling_max_freq=533000
p3s-thermal: would set policy4 scaling_max_freq=533000
p3s-thermal: would set policy0 scaling_max_freq=400000
   level 5, poll every 5 s
== 96 C
p3s-thermal: would stop: a.service
   level 5, poll every 5 s
== 93 C
   level 5, poll every 5 s
== 86 C
p3s-thermal: 86 C: last resort rearmed, stopped units stay stopped
   level 5, poll every 5 s
== 84 C
p3s-thermal: 84 C: level 4
p3s-thermal: would set policy7 scaling_max_freq=800000
p3s-thermal: would set policy4 scaling_max_freq=900000
p3s-thermal: would set policy0 scaling_max_freq=1300000
   level 4, poll every 5 s
== 70 C
p3s-thermal: 70 C: level 3
p3s-thermal: would set policy7 scaling_max_freq=1000000
p3s-thermal: would set policy4 scaling_max_freq=1200000
p3s-thermal: would set policy0 scaling_max_freq=1600000
   level 3, poll every 5 s
== 64 C
p3s-thermal: 64 C: level 2
p3s-thermal: would set policy7 scaling_max_freq=1300000
p3s-thermal: would set policy4 scaling_max_freq=1500000
p3s-thermal: would set policy0 scaling_max_freq=2210000
   level 2, poll every 5 s
== 50 C
p3s-thermal: 50 C: level 1
p3s-thermal: would set policy7 scaling_max_freq=1500000
p3s-thermal: would set policy4 scaling_max_freq=2080000
   level 1, poll every 5 s
### live run
  [files] p7=2080000 p4=2080000 p0=2210000
## 2 = 83000
  [files] p7=1000000 p4=1200000 p0=1600000
## something raises p7
  [files] p7=1000000 p4=1200000 p0=1600000
## remove big temp, others cool: must hold
## 2 = 45000
  [files] p7=1000000 p4=1200000 p0=1600000
## garbage read on big
  [files] p7=1000000 p4=1200000 p0=1600000
## big back at 45: step down
  [files] p7=2080000 p4=2080000 p0=2210000
## 4 = 96000
  [files] p7=533000 p4=533000 p0=400000
## all zones unreadable: must hold
  [files] p7=533000 p4=533000 p0=400000
## TERM
exit=0 after 405 ms
  [files] p7=2080000 p4=2080000 p0=2210000
## daemon log
p3s-thermal: started: stop at 95 C, units: a.service b.service
p3s-thermal: 83 C: level 3
p3s-thermal: policy7 scaling_max_freq=1000000
p3s-thermal: policy4 scaling_max_freq=1200000
p3s-thermal: policy0 scaling_max_freq=1600000
p3s-thermal: warning: cannot read zone big-thermal
p3s-thermal: zone big-thermal reads again
p3s-thermal: 45 C: level 2
p3s-thermal: policy7 scaling_max_freq=1300000
p3s-thermal: policy4 scaling_max_freq=1500000
p3s-thermal: policy0 scaling_max_freq=2210000
p3s-thermal: 45 C: level 1
p3s-thermal: policy7 scaling_max_freq=1500000
p3s-thermal: policy4 scaling_max_freq=2080000
p3s-thermal: 45 C: level 0
p3s-thermal: policy7 scaling_max_freq=2080000
p3s-thermal: 96 C: level 5
p3s-thermal: 96 C: stopping a.service b.service
FAKE systemctl --no-block stop a.service b.service
p3s-thermal: policy7 scaling_max_freq=533000
p3s-thermal: policy4 scaling_max_freq=533000
p3s-thermal: policy0 scaling_max_freq=400000
p3s-thermal: warning: cannot read zone big-thermal
p3s-thermal: warning: cannot read zone mid-thermal
p3s-thermal: warning: cannot read zone little-thermal
p3s-thermal: warning: cannot read zone gpu-thermal
p3s-thermal: restored policy7 scaling_max_freq=2080000
p3s-thermal: restored policy4 scaling_max_freq=2080000
p3s-thermal: restored policy0 scaling_max_freq=2210000
### --restore
p3s-thermal: restored policy7 scaling_max_freq=2080000
p3s-thermal: restored policy4 scaling_max_freq=2080000
p3s-thermal: restored policy0 scaling_max_freq=2210000
  [files] p7=2080000 p4=2080000 p0=2210000
```

## 5. Daemon install and undo (lead; not run)

```
scp staging/thermal/p3s-thermal staging/thermal/p3s-thermal.service <phone>:/root/
install -m755 /root/p3s-thermal /usr/local/bin/p3s-thermal
install -m644 /root/p3s-thermal.service /etc/systemd/system/p3s-thermal.service
echo 'STOP_UNITS=""' > /etc/p3s-thermal.conf     # list the heavy units here
/usr/local/bin/p3s-thermal --dry-run 65 72 82 92  # reads the real tables, writes nothing
systemctl daemon-reload && systemctl enable --now p3s-thermal
journalctl -u p3s-thermal -f
```
Undo: `systemctl disable --now p3s-thermal` (restores the caps), then remove the three files and
`systemctl daemon-reload`.

## 6. Verification on the phone

1. Before installing anything, find out whether the kernel policy is live:
```
lsmod | grep -E 'acpm_cpufreq'
grep . /sys/class/thermal/cooling_device*/{type,max_state,cur_state}   # expect cpufreq-cpu0/4/7 (max 18/16/16) and a devfreq one (3)
grep . /sys/class/thermal/thermal_zone*/{type,temp,trip_point_*_temp}
ls -d /sys/class/thermal/thermal_zone*/cdev[0-9]*                        # no entries = nothing bound
```
2. Load without installing anything (`coreutils`, part of Arch `base` [I]):
   `for i in 1 2 3 4 5 6 7 8; do timeout 120 sha256sum /dev/zero & done`
   The `timeout` ends it. Keep a second shell, start with 30 s, and have a fan ready.
3. Watch every 2 s:
```
while sleep 2; do date +%T
  for z in /sys/class/thermal/thermal_zone*; do echo -n "$(cat $z/type)=$(cat $z/temp) "; done; echo
  for p in 0 4 7; do echo -n "p$p cur=$(cat /sys/devices/system/cpu/cpufreq/policy$p/scaling_cur_freq) max=$(cat /sys/devices/system/cpu/cpufreq/policy$p/scaling_max_freq) "; done; echo
  grep . /sys/class/thermal/cooling_device*/cur_state
done
```
4. Pass: caps appear at 70 C and temperature levels off below about 90 C; caps lift after the load ends. With the
   daemon, its journal shows each level once; `scaling_max_freq` shows the lower of daemon and kernel caps.
5. If temperature keeps rising with all policies at minimum, CPU capping is not enough: stop the load and look at
   MIF/INT and charging (artifact 59, section 4).
