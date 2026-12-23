# 44. Review of `idle-pmu` (`69b9232c9`): Exynos 2100 idle PMU handshake

Read-only review. No phone, no build. Paths are in `src/wt-idle-pmu` unless marked `V:` (vendor files at the commit artifact 42 cites).

## Verdict: SAFE WITH CONDITIONS (no kernel change required first, if all the conditions below are met)

### Conditions for arming and enabling at every boot
1. The boot unit writes the parameter, checks it reads `Y`, and only then writes `0` to the `state1/disable` files.
2. Its `ExecStopPost` (not only `ExecStop`, which systemd skips when start failed) writes `1` to every `state1/disable`, so states are off before reboot or power-off (finding 1).
3. A boot-loop guard that does not depend on the command line (finding 2).
4. Sleep stays masked (check on the live phone) and no CPU is offlined (findings 3, 4).
5. Before trusting it unattended: several reboot and power-off cycles with the unit in place (confirm the states read disabled before shutdown goes on), then a soak of some hours with USB, storage, network and display traffic. Do not reboot with the states enabled as a test: that is the hazard in finding 1. If it must be probed, enable one secondary core only and accept that recovery may need the battery disconnected, or make the `NOTIFY_BAD` change first.

## Findings, most severe first

### 1. High (inferred, needs the phone): reboot and power-off call firmware without the handshake
`drivers/soc/samsung/exynos-pmu.c:540-541`: once `exynos2100_c2_inreboot` is set, `CPU_PM_ENTER` skips the handshake but returns `NOTIFY_OK` (`:550`), so `cpuidle-psci.c` still calls `CPU_SUSPEND`. The firmware stays armed. CPUs keep idling through `device_shutdown()`.
- The vendor probe comment names a power-off "without setting PMUCAL handled in CPU_PM_ENTER" as the thing its IPI guards against (`V:exynos-cpupm.c:1430-1438`). That file has no reboot gate. gs101 does skip the same way (`exynos-pmu.c` `gs101_cpu_pmu_offline`), so the pattern has precedent, on other silicon.
- Field data covers "unarmed" and "armed with handshake", not "armed without handshake". If such a core does not wake, shutdown can hang. `s3c2410wdt_shutdown()` (`drivers/watchdog/s3c2410_wdt.c:901-907`) stops the watchdog during `device_shutdown()`, so a hang after that point is not recovered. On this phone the key combination has failed before.
- Fix: return `NOTIFY_BAD` from `CPU_PM_ENTER` while in reboot, so firmware is not called (the CPU then loops in idle for the few seconds of shutdown). Userspace cover until then: condition 2. It does not cover forced reboots that skip unit stop.

### 2. High for unattended use: no way out of a boot loop
The command line is forced (`CONFIG_CMDLINE_FORCE=y`, from the image's IKCONFIG) and the parameter refuses early writes anyway (`exynos-pmu.c:645-646`). If arming or the first power-down hangs on some boot, the watchdog or panic reboot brings up the same unit, which arms again.
- Fix: the unit creates and syncs a marker file before arming and removes it after some minutes of healthy uptime; if the marker exists at start, it does nothing. Start the unit late, after sshd and the USB gadget.

### 3. Medium: system suspend is not gated
`CONFIG_SUSPEND=y`. Nothing in the port reacts to suspend. Vendor (`V:exynos-cpupm.c:949`, `system_suspended`) and gs101 (`sys_insuspend`) both stop the handshake there.
- Suspend to RAM (only if the firmware offers `SYSTEM_SUSPEND`; not checked): secondaries go down by `CPU_OFF` with no handshake (already broken before this change, per artifact 20). Then the `cpu_pm` syscore calls `cpu_pm_enter()` (`kernel/cpu_pm.c`, `cpu_pm_suspend`), which writes `CPU_INFORM = C2` and the GRP2 enable on cpu0 just before system suspend. The firmware would be told "core power-down" during a system suspend; outcome unknown.
- s2idle (`echo freeze`): with the states enabled, `find_deepest_state()` picks `state1` on every CPU (`drivers/cpuidle/cpuidle.c:96-100`, `:202`), so all eight can be off at once. In normal idle the owner of the hrtimer broadcast stays in WFI while an event is pending (`kernel/time/tick-broadcast.c:783-790`). This case is untested.
- Fix: while armed, veto suspend with a PM notifier (`PM_SUSPEND_PREPARE` returns `NOTIFY_BAD`). Until then keep sleep targets masked; this does not stop a direct write to `/sys/power/state`.

### 4. Medium: CPU hotplug is not handled
No `cpuhp` callbacks and no equivalent of the vendor `hotplug_ing` guard (`V:exynos-cpupm.c:1093-1141` runs `cal_cpu_disable`/`enable` around hotplug). `CPU_OFF` with the firmware armed is untested; it panicked here before the handshake existed. `KEXEC` and `HIBERNATION` are not set, so only sysfs `online` and suspend reach it.
- Fix: refuse offlining while armed (a `cpuhp` teardown callback returning `-EBUSY`), or port the vendor callbacks and test them.

### 5. Low: cpu6 and cpu7 differ from stock
Offsets and bit tables were compared. For cpu0-5 the second GRP1 entry writes and tests bit N+8, as the port does (`exynos-pmu.c:519-520`). For cpu6 stock writes bit 13 and tests 14; for cpu7 writes 14 and tests 15 (`V:flexpmu_cal_cpu_exynos2100.h:96,110`). `pmucal_clr_pend` ANDs the two, so stock as shipped never clears anything there. The port clears 14 and 15 when pending.
- The author's reading is right. It is a probable vendor typo, not proof that stock behaviour needs the port's write. If bit N+8 is something that should stay latched, the risk is a lost or delayed wake of cpu6/7. If the port's write were missing and needed, the sign would be rejected entries.
- Fix: none required. In the soak, compare cpu6 and cpu7 `rejected`, residency and wake response with cpu4 and cpu5. If they are odd, drop the second clear for cpu6/7 (that is exactly stock).

### 6. Low: diagnostic
`drivers/cpuidle/cpuidle-psci.c:248-264`. Bounded to once per CPU per cause, so no flood; cost on success is one per-CPU write on returns and one branch. `pr_warn` runs with IRQs off, and with `ignore_loglevel` plus `console=tty0` the print can add some milliseconds, once. No deadlock found. An ordinary interrupt race (firmware returns 0) also prints once per CPU each boot.
- Fix (optional, after bring-up): `pr_warn_once`/`pr_debug`, or `printk_deferred`.

## Checked and found sound
- Offsets: `CPU_INFORM` `0x860+4N`, GRP1 `0x108/0x10c`, GRP2 `0x200/0x208/0x20c`, base `0x15870000`, arming word `0xBFFFF000+0x54 = 0xBABECAFE`: all match the vendor files. Order (hint, then sequence) matches `pmucal_cpu_disable()`/`enable()`.
- Context: notifier uses only MMIO and a raw spinlock; no regmap, mutex or sleep. Arm and reboot paths use `irqsave`. Lock order is `cpu_pm_notifier.lock` then `exynos2100_c2_lock`; never reversed. Writes to the parameter are serialised by the param mutex (`kernel/params.c:589-594`).
- Arming race: a CPU that entered before registration has IRQs off; the kick IPI ends its `CPU_SUSPEND`, and `smp_call_function(wait=1)` finishes before the arming word is written. A CPU that sees only `CPU_PM_EXIT` runs an idempotent undo. The arm loop clears every CPU's `CPU_INFORM`; harmless then.
- Error paths: `CPU_PM_ENTER_FAILED` undoes the hint. A firmware return (interrupt race or error) goes through `cpu_pm_exit()`. Return values of the rewritten enter function match the old macro; RCU handling is unchanged.
- Cluster (inferred, firmware behaviour not checkable): state `0x10000` is a core-level power-down and the hint is C2 only; the vendor cluster modes use other hints and sequences that are not ported. cpu7 is alone in its cluster, so the field run already had a whole cluster's cores in the state.
- Entry between "notifier registered" and "armed": the handshake runs against unarmed firmware. The vendor probe has the same order and window (`V:exynos-cpupm.c:1426-1438`). Under condition 1 no CPU calls `cpu_pm_enter()` then, as the states are still disabled.
- Core state across power-down: GICv3, arch timer and FPSIMD register CPU PM notifiers that restore on exit (`irq-gic-v3.c`, `arm_arch_timer.c`, `fpsimd.c`). The built config has `PERF_EVENTS`, CoreSight and SDEI off, and no `ARM_PMU` or KVM option set, so no hardware PMU counters are in use. Enabling perf later needs `ARM_PMU`, which brings its own CPU PM notifier.
- PMU node `samsung,exynos2100-pmu` (`exynos2100.dtsi:1337-1340`) is not bound by `exynos_pmu`; its other user (syscon-reboot, `0x3c00`) touches other registers.
- DT states (`exynos2100.dtsi:156-190`): latencies and residencies match the stock values in artifact 31; `local-timer-stop` errs on the safe side (broadcast is used). Built config: `NO_HZ_IDLE`, `HZ=250`, no high-res timers, `menu`, so a broadcast wake is tick-granular, like other timers in this config. States stay default-off in the kernel; keep it that way.

## Not checked
Anything on the phone; firmware (EL3, ACPM) behaviour; whether `SYSTEM_SUSPEND` is offered; the live rootfs masks; who uses the vendor's `C2_ENTER` veto (`V:exynos-cpupm.c:960`, not ported) and whether UFS, USB or DP need such a veto here; whether a warm reboot clears the arming word; the build results and hashes in artifact 42.
