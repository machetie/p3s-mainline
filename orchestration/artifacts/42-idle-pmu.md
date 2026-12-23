# 42. Rejected CPU idle entry: PMU handshake for Exynos 2100 (`idle-pmu`, merged4)

**Nothing here was run on the phone.** Compiled and packed only.

## Why `state1` is rejected

**The root cause is not established from code; the diagnostic decides it.** `rejected` (`drivers/cpuidle/cpuidle.c:338`) counts every negative return from the enter callback. What the code allows:

| Cause | Verdict | Evidence |
|---|---|---|
| `cpu_pm_enter()` fails (a notifier refuses) | Ruled out by reading | The macro is at `include/linux/cpuidle.h:311-336`. Active notifiers with this config are arch timer, GICv3 and FPSIMD (no SDEI, CoreSight, KVM, MPAM or `ARM_PMU` set; `exynos-pmu` does not bind our PMU node; display modules register none). Their only returns are `NOTIFY_OK`/`NOTIFY_DONE`: `irq-gic-v3.c:1491`, `arm_arch_timer.c:982`, `fpsimd.c:2062,2064` |
| Firmware returns an error (DENIED, INVALID_PARAMS) | Open | `drivers/firmware/psci/psci.c:136`, `psci_to_linux_errno()` |
| Firmware returns **SUCCESS without powering down** | Open, likely | `arch/arm64/kernel/suspend.c:149-150`: `if (!ret) ret = -EOPNOTSUPP;`, so this also counts as `rejected` |
| Wrong power-state format | Unlikely, check at boot | `0x10000` is stock's value. In the original format bit 16 = power down. If the firmware reports the extended format (bit 1 of `CPU_SUSPEND` features), the kernel would treat it as standby and pass no resume address. merged4 prints the features word |
| PMU handshake missing | **Main suspect** | Stock does it around every entry; we did not (below) |

## Stock versus this port

`V:` = https://github.com/exy2100/android_kernel_samsung_universal2100 at `34237952ad8c476c274856c997f7c6e4e92a9946` (community copy of Samsung source, not the HZC2 binary). Files under `drivers/soc/samsung/`.

Quoted from stock:
- `V:cal-if/pmucal_cpu.c`, `pmucal_cpu_disable()`: `pmucal_powermode_hint(cpu_inform_c2)`, then the `coreNN_off` sequence. `_enable()`: hint clear, then `coreNN_on`.
- `V:cal-if/exynos2100/flexpmu_cal_powermode_exynos2100.h`: CPU_INFORM for cpu N at `0x15860000 + 0x860 + 4N`. `cal_data.c:292` and `flexpmu_cal_define_exynos2100.h`: `cpu_inform_c2 = 1`, clear = 0. Same offsets and values as gs101.
- `V:cal-if/exynos2100/flexpmu_cal_cpu_exynos2100.h`: PMU_INTR_GEN `0x15870000`. Off: set bit N of `0x200`; clear bits N and N+8 in `0x10c` if pending in `0x108`. On: clear bit N of `0x200`; clear bit N in `0x20c` if pending in `0x208`.
- `V:cal-if/pmucal_rae.c`: these are plain MMIO writes (SMC only for base `0x19C20000`).
- `V:exynos-cpupm.c` probe: `cal_cpu_enable` for online CPUs, register the CPU PM notifier, IPI all CPUs, write `0xBABECAFE` to `0xBFFFF054`. Comment: "The power off sequence is executed after CPU_STATE_SPARE is filled."

Choices and inferences:
- cpu6 and cpu7 differ from stock. Stock's second `0x10c` entry writes bit 13 (cpu6) or 14 (cpu7) but tests bit 14 or 15; `pmucal_clr_pend()` writes `pending & test_mask & write_mask`, which is then always 0, so stock clears nothing there. The port clears bit N+8 as gs101 does. cpu0-5 match stock.
- `0xBFFFF000` is outside our DT memory (first bank ends `0xb8a00000`) and inside stock's `el3mon_reserve` (`0xbff80000`, 0x80000). That a non-secure write works is inferred from stock doing it.
- Not ported: cluster power-down, the cancel flag at `0xBFFFF02C` (stock uses it only for cluster modes), CPU hotplug callbacks, suspend hooks.
- That the missing handshake is what makes entry fail is **inferred**.

## Change (branch `idle-pmu`, worktree `src/wt-idle-pmu`, laptop and build host, `69b9232c9`)
On `typec-replug`, where the pending typec change is now committed on the laptop (`9bb94e4f2`). The build host's `wt-replug` still holds it uncommitted (identical file).

- `drivers/soc/samsung/exynos-pmu.c`: the handshake, keyed on a `samsung,exynos2100-pmu` node. The driver does **not** bind that node. **Off until `echo Y > /sys/module/exynos_pmu/parameters/exynos2100_c2`**; one way until reboot. Nothing is mapped or written before that. After arming, the notifier acts only on CPUs that call `cpu_pm_enter()`.
- `drivers/cpuidle/cpuidle-psci.c`: one `pr_warn` per CPU per cause.
- `drivers/firmware/psci/psci.c`, `include/linux/psci.h`: keep the raw firmware return; print `psci: CPU_SUSPEND features: N` at boot.
- States stay disabled by default. Config identical to merged3.

## Outputs
| File | sha256 |
|---|---|
| `out/boot-v103-merged4-hs.img` | `da42a780500330854f020daa763b88178355bc355fdfc4762627df489e46ab7e` |
| `out/modules-v103-merged4.tar.xz` (22 modules) | `e38be6eb73a38dbeca5f990f699ee89758e739e689329bda88371ec89921fd3b` |
| `out/extmods-merged4/p3s_dp.ko` (not in SHA256SUMS) | `c24fb74779575fd0a6951fed14d51a387d1b648ba86b650d17e9983f8dea4c67` |
| `out/extmods-merged4/p3s_dpkms.ko` (not in SHA256SUMS) | `1c026e909ffb75a70cfa147b71a14349496c533cd0bee07dc2d1896c05d66fc5` |

Both display modules are byte-identical to `extmods-phase2` (built from copies of `dp-phase2/` in `dp-merged4/`).

Build: build host `build/v103-merged4-hs/build-merged.sh -hs exynos2100-p3s-hs` (merged3 script, only source dir and names changed). `BUILD_OK`, `EMBED_OK`, `KO_UNCHANGED`, all four config checks, 0 `warning` lines (kernel and display modules, `W=1` for the latter only), `checkpatch.pl` clean. Image and tarball sha256 equal to the build host, `avbtool verify_image` pass, `unpack_bootimg` payloads `cmp` equal, size 67108864, module file list same as merged3, `sha256sum -c SHA256SUMS` all OK.

## On-phone test (lead)

**The new risk:** until now entry failed safely. A core that now powers down may never wake, and the handshake or the arming write could also hang or reset the SoC.

0. Keep the rollback pair ready: `out/boot-v103-merged3-hs.img`, `out/modules-v103-merged3.tar.xz`, `out/extmods-merged3/`; owner can reach download mode. Install as artifact 36 describes, with the merged4 files.
1. Prerequisites: artifact 25 steps 1-4 passed (watchdog reset and panic reboot seen working). Fan on. `sync`. Keep `dmesg -w` open. Do not offline any CPU. No suspend.
2. After boot:
   ```
   dmesg | grep -E 'CPU_SUSPEND features|PSCIv'
   cat /sys/module/exynos_pmu/parameters/exynos2100_c2          # N
   grep . /sys/devices/system/cpu/cpu1/cpuidle/state1/{name,disable,usage,rejected,time}   # disable 1
   ```
   A features value of 0 or more with bit 1 set (value & 2): **stop** and report, the power-state format is wrong for this firmware. A negative value means the query is not supported (original format): continue.
3. **Baseline, not armed, cpu1 only** (same safety as what merged3 already did):
   ```
   d=/sys/devices/system/cpu/cpu1/cpuidle/state1; echo 0 > $d/disable; sleep 5; echo 1 > $d/disable; grep . $d/{usage,rejected,time}; dmesg | grep 'CPUidle PSCI'
   ```
   Record the message. **Go on to step 4 only if it says `firmware returned 0` or `returned -3`.** On `cpu_pm_enter() failed`, `-1`, `-2` or no message: stop, do not arm, report.
4. **Arm.** First check every `cat /sys/devices/system/cpu/cpu*/cpuidle/state1/disable` is 1. Then wait and check the phone still works:
   ```
   sync; echo Y > /sys/module/exynos_pmu/parameters/exynos2100_c2; sleep 30; dmesg | tail
   ```
   Expect `exynos-pmu: exynos2100 CPU idle handshake armed`.
5. **One core, a fresh one (cpu2, so the once-per-CPU message can print again), 5 s, one command line** so it is re-disabled even if the shell is slow:
   ```
   d=/sys/devices/system/cpu/cpu2/cpuidle/state1; sync; echo 0 > $d/disable; sleep 5; echo 1 > $d/disable; grep . $d/{usage,rejected,time}; dmesg | grep 'CPUidle PSCI'
   ```
   Good: `usage` rising, `rejected` about 0 or small, `time / usage` of the order of 1000 us or more, `time` a large part of 5000000.
6. If good: repeat for 60 s; then `taskset -c 2 true` (the core must answer); then cpu1-3, then cpu4 alone, cpu5, then cpu0; cpu6 and cpu7 last, one at a time (their sequence differs from stock). 10 minutes of normal use and USB/network traffic before trusting it. Then run artifact 31's temperature comparison (states enabled versus disabled).

### What the messages mean
| Message | Meaning |
|---|---|
| `cpu_pm_enter() failed: E` | A kernel notifier refused; firmware was never called. The handshake is not the fix |
| `firmware returned 0, errno -95` | Firmware said SUCCESS but did not power the core down (wake already pending, or it skipped power-off). Before arming this points to the missing handshake |
| `firmware returned -1, errno -95` | NOT_SUPPORTED |
| `firmware returned -2, errno -22` | INVALID_PARAMS: power-state value or format |
| `firmware returned -3, errno -1` | DENIED |
| no message, `usage` 0, `rejected` 0 | State never selected (or tick broadcast entry failed). Not a result |

Occasional `rejected` with code 0 is normal (interrupt raced the entry); the message prints once even then. Judge by the ratio to `usage`.

### Stop conditions
- Hang, reboot, or `lockup` in dmesg: after reboot the parameter is N and states disabled. Collect `/sys/fs/pstore`. Do not retry; report.
- `rejected` still rising as fast as before with `usage` 0: re-disable and report the message. Do not widen to more cores.
- `usage` rising but `time / usage` of only tens of us: returns at once, no power saving; report.
- Any UFS, USB or clock error after arming: reboot (the only way to disarm) and report.

## Left open
- Whether arming alone changes anything for CPUs with the state disabled (they use WFI, so it is not expected to).
- System suspend with the handshake armed is not handled.
