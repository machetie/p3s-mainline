# 31. Idle heat: CPU idle states and tickless idle

No phone contact. **Nothing here has been booted.**

## Headline
- Stock parameters for Exynos 2100 idle states were found, but **a device tree entry is not all stock does**: its kernel also programs the PMU around every entry. We have not ported that. **c2 is not expected to work yet, and enabling it is not known to be safe.**
- The S21+ port (t2s-mainline) ships the same three states **enabled**, without that PMU setup. Nothing in its docs says whether they are ever entered or cool anything.
- The part that can be tested now is `NO_HZ_IDLE=y`. The idle states are present but disabled.
- There is no shallow or retention state to start with. Stock has exactly one state per cluster, a core power-down.

## Findings

### Parameters (quoted from stock `stock/HZC2-XSA/vendor_boot.img`, DTB decompiled with `dtc`)
| Cores | Stock node | `arm,psci-suspend-param` | entry / exit / min residency (us) |
|---|---|---|---|
| cpu0-3 (A55) | `ananke-cpu-sleep`, name `c2` | `0x10000` | 70 / 160 / 2000 |
| cpu4-6 (A78) | `hercules-cpu-sleep` | `0x10000` | 150 / 190 / 2500 |
| cpu7 (X1) | `hera-cpu-sleep` | `0x10000` | 235 / 220 / 3500 |

- Second source: `arch/arm64/boot/dts/exynos/google/gs101.dtsi` in our tree has the same three sets of numbers. It adds `local-timer-stop`; stock does not have it.
- `psci { compatible = "arm,psci-1.0"; method = "smc"; }`. `dtbo.img` (8 overlays) has no `idle-states`.
- Deeper modes (`cpd_cl0..2`, `dsupd`, `sicd`, target residency 10000 us) are under `samsung,exynos-cpupm`: vendor driver only, not PSCI DT states. Not touched.

### What stock does around the PSCI call (quoted from exy2100 `lineage-23.2`, a LineageOS-style fork of Samsung source, not the HZC2 binary)
- `drivers/soc/samsung/exynos-cpupm.c`: on `CPU_PM_ENTER` it calls `cal_cpu_disable(cpu)` ("Configure PMUCAL to power down core"), on exit `cal_cpu_enable(cpu)`.
- `cal-if/exynos2100/flexpmu_cal_cpu_exynos2100.h`, `coreNN_off`: at PMU_INTR_GEN `0x15870000`, set bit N of `GRP2_INTR_BID_ENABLE` (0x200) and clear pending bits in `GRP1_INTR_BID` (0x108/0x10c). `coreNN_on` undoes it (0x208/0x20c).
- Same file, probe: writes `0xBABECAFE` to `0xBFFFF000 + 0x54`. Comment: "The power off sequence is executed after CPU_STATE_SPARE is filled."
- The offsets equal mainline's `GS101_GRP*_INTR_BID_*`. Mainline `drivers/soc/samsung/exynos-pmu.c` does this for gs101 only and says the hints are "required to be programmed in addition to the standard PSCI calls to have functional CPU hotplug and CPU idle states". Our PMU node is `samsung,exynos2100-pmu`, which has no such handling.

### Inferred, not proven
- `0x10000` has the power-down bit set in the original PSCI power-state format. Which format this firmware uses cannot be checked offline; stock's own comment says "power down core".
- The missing PMU setup may explain the earlier `CPU_OFF` panic: stock runs the same `cal_cpu_disable` for hotplug.
- Without the setup, `CPU_SUSPEND` may return early, be refused, or work; a core that powers down and never wakes cannot be ruled out.

### Other trees
- **t2s-mainline** (S21+, local clone):
  - `kernel/dts/exynos2100-t2s-firstlight-v113.dts` has `idle-states` with param `0x10000` and the same latencies, `cpu-idle-states` on all 8 CPUs, no `local-timer-stop`, not disabled. `kernel/config/t2s.fragment` sets `CPU_IDLE=y`, `ARM_PSCI_CPUIDLE=y`.
  - No PMU_INTR_GEN or `0xBABECAFE` code was found in the clone. No statement about cpuidle stability or effect was found in `README.md` or `docs/`.
  - Its PSCI `method` is `hvc` (its comment: the bootloader loads the H-Arx hypervisor and patches the DT). Ours is `smc`, from the built-in DTB.
  - `tools/build.sh`: "when the stock EL2 PSCI CPU_OFF returns, park the CPU in wfe/wfi instead of BUG()ing". So the S21+ saw `CPU_OFF` return too.
- unboundsrv: a search of the local clone found no `idle-states`, `suspend-param` or `NO_HZ`; artifact 23 says no suspend, no idle states. Their 46-54 C idle is without them.
- omnipha (`src/omnipha-linux`): no Exynos 2100 idle states.
- `Leandro-74/o1s-mainline` `exynos2100-o1s.dts`: no idle states. `maxxponyata-sys/linux-o1s`, `exynos2100-o1s-dts`, `exynos2100-acpm`: no file named for a 2100 DT, cpupm or cpuidle; patch contents were not read.
- Stock `boot.img` contains no DTB (scanned). `recovery.img` was not scanned.

## What was built
- Branch `idle-states` from `extdisp` (`3de0e3647`), in a new worktree `src/wt-idle` (laptop and <build-host>; same tree hash). `extdisp` and `wt-extdisp` were not changed. Laptop commit `7e32a6ebe`, <build-host> `ced573591`.
  - `exynos2100.dtsi`: three states, `cpu-idle-states` on all 8 CPUs, `local-timer-stop` added (inferred from gs101).
  - `cpuidle-psci.c`: every DT state gets `CPUIDLE_FLAG_OFF`. It registers disabled; `echo 0 > .../stateN/disable` enables it per CPU. A reboot disables it again.
- Config, on top of artifact 25: `NO_HZ_IDLE=y`, `HZ_PERIODIC` off (plus `NO_HZ_COMMON`, `TICK_ONESHOT`). `HIGH_RES_TIMERS` stays off as before; not needed for this.
- <build-host> `build/v103-extdisp-wd-idle-hs/build-idle.sh`. Only the `-hs` variant.
- `cpuidle.off=1` is **not** a usable fallback: `CMDLINE_FORCE=y` ignores the bootloader command line. The default-off flag replaces it.

## Outputs
In `out/`, appended to `out/SHA256SUMS`:
- `boot-v103-extdisp-wd-idle-hs.img` `776890aaff74b0326c184abffd227709db1337700fee47fd554d546b6a156e76`
- `modules-v103-extdisp-wd-idle.tar.xz` `a77c8374ff57365d7639f791b4f6ec784b5f8905cfb3b71f942ae00fa5490326` (22 modules, same set as `-wd`)

Artifact 25's warnings still apply (lockups panic from boot; blacklist `s3c2410_wdt` before installing the tarball).

## Checks
| Check | Result |
|---|---|
| Build, `-hs` | pass: `BUILD_OK`, `EMBED_OK`, 0 lines matching `warning`, `KREL=7.3.0-p3s-rescue+`. A first run stopped at my own config check, which wrongly required `HIGH_RES_TIMERS=y`; the check was corrected |
| Modules unchanged by the second pass (`KO_UNCHANGED`, `sha256sum -c ko.before`) | pass |
| `CONFIG_OK`, `WD_CONFIG_OK`, `IDLE_CONFIG_OK` | pass, both passes |
| Config diff against `-wd-hs` | `HZ_PERIODIC`->`NO_HZ_IDLE`, `NO_HZ_COMMON`, `TICK_ONESHOT`; **cpuidle governor changed from `ladder` to `menu`** (Kconfig default once tickless); `NTP_PPS` symbol no longer offered |
| Built DTB (decompiled) | 3 states with the values above; 8 `cpu-idle-states` |
| 22 modules vermagic | `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` |
| Command line in `Image` | same as artifact 25 |
| `unpack_bootimg` payload `cmp`, header diff against `-wd-hs` | pass; only kernel size differs (21613056 -> 21680640) |
| `verify_image` (as `boot.img`), size 67108864, AVB algorithm NONE | pass |
| `sha256sum -c` | all 16 OK; old lines unchanged |
| `wt-extdisp` (laptop, <build-host>) and `wt-idle` (<build-host>) | clean; no `rebase-apply` left |
| Packed kernel contains `cpu-little-sleep` | pass |
| Default-off flag, driver registration | **not tested** (needs a boot) |

## On-phone test (for the lead; none of this has been run)

Back-out at any point: flash `boot-v103-extdisp-wd-hs.img` and install `modules-v103-extdisp-wd.tar.xz`. Always install the tarball that matches the image (same release string, different layouts). Keep that pair ready before starting.

### Fair comparison
Hold these the same in every arm: same cable or monitor (measure both setups, never compare across them), battery within a few percent (charging heat changes with charge level), same screen state, same room spot, no case, same services, `exynos_acpm_thermal` and `exynos2100_acpm_cpufreq` loaded. After boot wait 15 minutes without logging in repeatedly, then log for 10 minutes:
```
for i in $(seq 60); do
  date +%s; for z in /sys/class/thermal/thermal_zone*; do echo "$(cat $z/type) $(cat $z/temp)"; done
  cat /sys/class/power_supply/*/capacity 2>/dev/null
  sleep 10
done > /root/idle-$(uname -v | tr -c 'A-Za-z0-9' _)-ARM.log
grep -E 'arch_timer|IPI' /proc/interrupts; sleep 60; grep -E 'arch_timer|IPI' /proc/interrupts
```
(replace `ARM` with A, B or C). Compare the mean of the last 10 minutes. Let the phone cool between arms; repeat A at the end if the difference is under 3 C.

- **Arm A:** current `boot-v103-extdisp-wd-hs.img` (periodic tick).
- **Arm B:** new image, states left disabled. Check first:
  - `zcat /proc/config.gz | grep NO_HZ` if present; otherwise the `arch_timer` counts over 60 s should be far below A's (A is about 15000 per CPU).
  - `grep . /sys/devices/system/cpu/cpu*/cpuidle/state1/{name,disable,usage}`: name `cpu-*-sleep`, disable `1`, usage `0` on all 8. If the files are missing, the driver did not register: `dmesg | grep -i -E 'psci|cpuidle'`.
  - The kernel version string is the same as A's. Also record `cat /sys/devices/system/cpu/cpuidle/current_driver` (expect `psci_idle`), `current_governor_ro` or `current_governor` (`menu`) and `cpu1/cpuidle/state1/default_status` (`disabled`).
  - `grep -A3 'Broadcast device' /proc/timer_list` and record it.
  - A vs B is **not** `NO_HZ_IDLE` alone: B also registers `psci_idle`, runs the `menu` governor instead of `ladder`, and enables tick broadcast (because of `local-timer-stop`, even with the states disabled). The only timer in our DT is the arch timer, so the broadcast device is expected to be the hrtimer one (inferred).
- **Arm C (not recommended yet; decide deliberately):** may do nothing, work, or hang. If run: first pass artifact 25 test step 3 and have systemd feed the hardware watchdog, `sync`, keep the console or `dmesg -w` open, then on **one little core only, not cpu0**:
```
d=/sys/devices/system/cpu/cpu1/cpuidle/state1   # name shows as cpu-little-slee (truncated)
echo 0 > $d/disable; sleep 10; grep . $d/{usage,rejected,time}; echo 1 > $d/disable
```
  - `usage` and `rejected` both stay 0: never selected, or broadcast entry failed and it fell back to WFI. Not a result either way.
  - `rejected` rising: firmware refuses. Stop; nothing to gain.
  - `usage` rising but `time / usage` far below the sleep length: returns at once, no power-down.
  - Hang or reboot: check `/sys/fs/pstore`. The states come back disabled.
  - Do not offline any CPU.

## Left to do
1. Port the handshake for Exynos 2100 (in `exynos-pmu.c`, gs101 path plus a `pmu-intr-gen` node at `0x15870000`, and the `0xBABECAFE` arming write at `0xBFFFF054`; whether that page is excluded from our RAM was not checked). Stock 2100 also reads per-CPU words at `0xBFFFF02C` on exit for a cancel flag; these probably take the place of gs101's `CPU_INFORM` (inferred; whether stock writes `CPU_INFORM` was not checked). Needs its own review, since it writes PMU registers at boot.
2. Then run arm C.

## Other heat levers noticed (nothing changed)
- **Charging with the monitor** (likely part of the 20 C; not measured): the battery node allows `voltage-max-design-microvolt = <4400000>` and the charger driver programs that float voltage, so the phone tops up to full the whole time. Artifact 23 has a 75-80 % limit method (raw I2C). Measure `current_now` with and without the monitor before changing anything.
- **USB SuperSpeed PHY:** the non-`hs` DTB sets `maximum-speed = "super-speed"`. Compare `-hs` against non-`-hs` with the monitor attached.
- **Monitor test without charging:** the difference between "monitor attached" and "monitor attached, charge input limited" separates charger heat from USB host heat.
- **cpufreq** must be loaded at every boot (nothing autoloads it, artifact 20).
- **Screen:** blank and dim when idle (artifact 23).
