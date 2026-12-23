# 71. Suspend on p3s: analysis, patches, test plan

2026-12-23. **Nothing was run on the phone. Nothing was flashed. No boot image was built.**
Labels: **V** verified (read in source/log), **I** inferred, **A** assumed.

## Summary

- s2idle (`freeze`) is the first target: device callbacks and wake IRQs only.
- Deep (`mem`) is **unsafe today** and cannot work: the SoC PMU sleep sequence does not exist in mainline or in our tree. The series removes `deep` on Exynos 2100 (`mem` then means s2idle).
- Recovery is the main risk: `s3c2410_wdt` stops itself in its suspend callback, so a hung suspend does not reset the phone. **V** (`drivers/watchdog/s3c2410_wdt.c:909-926`)

## 1. omnipha `fix/suspend-148`

[Issue #148](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/148) (closed; "Deferred by owner"), [compare](https://github.com/omnipha/linux-samsung-s21-exynos2100/compare/main...fix/suspend-148): `c538e038c` audit and probe script, `2e219561b` implementation, `7b0e234ba` measurements. All **V** as their claim (boot v97):

| Item | Their result |
|---|---|
| `/sys/power/state`, `mem_sleep` | `freeze mem`, `s2idle [deep]`: the firmware advertises PSCI `SYSTEM_SUSPEND` (this answers the open question in artifact 44) |
| RTC alarm while awake | works; PMIC IRQ and child RTC IRQ counted once each |
| `pm_test=freezer` | pass |
| `pm_test=devices`, `platform`, real `freeze` | `-EIO`, no hang; abort in `dpm_suspend()` |
| First failure | `brcmfmac ... Timeout on response for entering D3 substate` (-5) |
| Failures on abort-resume | `s6sy761_resume returns -19` (touch dead until reboot); UFS `hibern8 exit failed 5`, recovered by `host_reset` |
| Never reached | `s2idle_loop()`, any wake by alarm or power key |
| Listed as missing | PCIe/brcmfmac PM, pinctrl suspend, CMU `suspend_regs`, regulator suspend states, PMU/cpuidle, userspace policy |

Their tree had no cpuidle and no watchdog; ours has both, so their "no hang" results do not carry over. **I**

## 2. Exynos 2100 deep sleep: vendor sequence

Source: [FlopKernel](https://github.com/FlopKernel-Series/flop_exynos2100_kernel) at `dc17ad0` (not the copy artifact 42 cites; line numbers differ). Paths under `drivers/soc/samsung/`. **V** unless marked.

Order, from the `exynos-pm` syscore (runs on cpu0, secondaries already off, IRQs off):

1. `exynos_pm_syscore_suspend()`: cancel if the modem is in reset (`CONFIG_CP_PMUCAL`).
2. `exynos_set_wakeupmask(SYS_SLEEP)` (`exynos-pm.c`), DT values from node `exynos-pm` in the vendor `exynos2100.dts`:

| Write | Address | Value |
|---|---|---|
| EINT wake mask 0, 1 | PMU `0x15860000` + `0x60c`, `0x610` | `exynos_eint_wake_mask_array[]`, built by vendor pinctrl `irq_set_wake` (bit set = masked) |
| WAKEUP_STAT clear | + `0x3b50`, `0x3b54` | 0 |
| WAKEUP_INT_EN | + `0x3b44` | `0x52f6f` |
| WAKEUP2_INT_EN | + `0x3b64` | `0x9b`; `0x83` when no USB-L2 OTG (bits `0x18` removed) |
| vGPIO2PMU enable | `0x159a0000` + `0x288` | `0x19` |

   Named `0x3b50` bits: 0 RTC alarm, 13 EINT, 18 USB_REWA, 19 USBDP; CP and APM mailboxes are also enabled by `0x52f6f`.
3. `cal_pm_enter(SYS_SLEEP)` = `pmucal_system_enter()` (`cal-if/pmucal_system.c`):
   a. `CPU_INFORM(this cpu)` (`0x15860860 + 4N`) = **4** (`CPU_INFORM_SLEEP`; 5 = with HSI1 on). Idle uses 1 (C2).
   b. Save `save_sleep[]` (`cal-if/exynos2100/flexpmu_cal_system_exynos2100.h:237-3050`): about 2800 conditional save/restore entries over PMU, CMU and SYSREG blocks.
   c. `enter_sleep[]` (same file `:225-236`):
      - `0x15870200` set bit 0 (GRP2 enable); clear-pend `0x1587010c` bit 0 (status `0x108`)
      - `0x15861044` set bit 3 (CLUSTER0_CPU0_INT_EN)
      - `0x11000800` clear bit 24 (HSI1 controller option)
      - `0x1a333f00` = `0xff0005`, `0x1a333f04` = `0xff0005`, `0x1a333f08` = `0xff0001`, `0x1a333f0c` = `0xff0001`
4. PSCI `SYSTEM_SUSPEND` (generic `psci_system_suspend_enter`). The DT `suspend_psci_idx = 0x400` has no user I found in `drivers/`. That the generic call is what runs is **I**.
5. Resume, `exynos_pm_syscore_resume()`: early wake if the APM "APSOC down" count did not change.
   - Normal (`exit_sleep[]`, `:3051-3113`): `0x3b44`, `0x3b64` = 0; clear-pend `0x15871b0c`/`0x1f0c`; `0x15870200` clear bit 0; clear-pend `0x1587020c`; `0x15861044` clear bit 3; ACD channels `0x1a333f00-0c` = `0xff0005`; CSIS/DPUB early-wakeup `0x1a330a20/24/50/54`; `BUS_COMPONENT_DRCG_EN` = all ones in about 20 SYSREG blocks; `TOP_OUT` `0x15863b20` atomic set bits `0xa-0xc, 0xe-0x13`; `AUD_OUT` `0x158618a0` bit `0xb`; EVT1.0 stretcher writes. Then restore the `save_sleep[]` list.
   - Early (`earlywkup_sleep[]`, `:3114-3140`): same masks and GRP2 undo, plus `0x15863c10` clear bit 14, clear-pend `0x1587040c`; restore; `CPU_INFORM` cleared.
   - Then vGPIO2PMU enable = 0.
6. Idle handshake off during suspend: `exynos-cpupm.c` sets `system_suspended` in `suspend_noirq` and ignores CPU PM events.

APM firmware: I found **no** suspend or resume IPC message. `acpm_enter_wfi()` (`ACPM_IPC_PROTOCOL_STOP`) is called only from the reboot op; a grep of the whole `acpm/` directory finds no suspend, resume, syscore or `dev_pm_ops`. The APM is told through `CPU_INFORM` and the sequencer registers. The arming word `0xBFFFF054 = 0xBABECAFE` (artifact 42) is a boot-time write. **V** by grep of this tree; firmware behaviour unknown.

Mainline and our tree compared:

| Vendor step | Ours | Gap |
|---|---|---|
| Wake masks, WAKEUP_INT_EN, vGPIO | none; there is no arm64 `exynos-pm.c` in our tree | all of it |
| EINT wake mask | `pinctrl-exynos.c` records it in `set_wake`, but `exynos2100_pin_ctrl` has no `.suspend` | never written |
| `CPU_INFORM` = 4, `enter_sleep` | only C2 = 1 from the idle handshake | missing; if armed, `cpu_pm` syscore writes C2 just before system suspend (artifact 44 finding 3) |
| `save_sleep`/restore | `clk-exynos2100.c` has no `suspend_regs` (`:479`, `:2591`); `samsung_clk_extended_sleep_init` is not used for 2100 | all clock state |
| `exit`/`earlywkup` | none | missing |
| CPU offline | `CPU_OFF` with no handshake | unsafe while armed |
| Regulators | no `regulator-state-mem`, no suspend ops | rails stay as they are |

## 3. Drivers (our merged6 tree)

| Driver | Today in s2idle | Minimal fix | In series |
|---|---|---|---|
| `brcmfmac` PCIe (module) | D3 timeout aborts suspend (their log; same driver) **I** | unload before suspend; root cause needs the phone (ticket T1) | hook script |
| `pci-exynos` 2100 | `suspend_noirq`/`resume_noirq` return 0 (`:1274-1297`) | none for s2idle; needed for deep (T2) | no |
| `s6sy761` touch | rails are always-on, so resume sees no boot event, returns -19 before `enable_irq()` | accept a running chip on resume | yes |
| `ufs-exynos` | hibern8 exit failed once on abort-resume, host reset recovered | do not guess; `spm_lvl` sysfs knob in the test plan (T3) | no |
| `dwc3-exynos` / PHY | clocks and rails off; USB gadget (ssh, serial) drops | none; capture by pstore and after resume. PHY driver has no PM ops | no |
| `s2mps23` power key | `wakeup-source`, `enable_irq_wake` | works as is **I**; reworked with RTC patch | yes |
| `rtc-s2mps23-acpm` | no alarm, `rtcwake` impossible | their ALARM0 + PMIC irq domain | yes |
| `gpio-keys` volume | no `wakeup-source`: do not wake | none (deliberate) | no |
| `max77705` MFD | disables IRQ, arms wake (`mfd/max77705.c:137-159`); lazy disable, so an event should still wake. Any charger/CC event wakes | none; watch for spurious wakes **I** | no |
| `max77705` charger/typec | no PM ops; work may run late | none until seen to fail | no |
| `s3c2410_wdt` | stops the watchdog on suspend, restarts on resume | none; see test plan | no |
| `simpledrm` / DECON0 | no PM ops; memory is retained, command-mode panel keeps its image and stays lit | blank the backlight from userspace; panel sleep is panel-KMS work | no |
| `p3s_dpkms` | no PM ops; DECON2 keeps scanning | `drm_mode_config_helper_suspend/resume` | diff file |
| `p3s_dp` | no PM ops, manual bring-up module | unload or unplug before suspend (T4) | no |
| `panfrost` staged bring-up | has runtime and system PM ops (`panfrost_device.c:624`); they return early while DRM is not yet registered (`:486`, `:528`, `:555`, `:604`), so a partly staged GPU is not saved. Untested **I** | suspend only with the bring-up complete or not started (T5) | no |
| ACPM cpufreq, TMU, MIF | no PM ops; APM and timers come back with the SoC in s2idle | none for s2idle; TMU reinit and frequency restore for deep (T2) | no |
| clock drivers, pinctrl retention | no effect in s2idle | deep only (T2) | no |
| Idle handshake (`exynos-pmu`) | armed: all 8 cores may power down in s2idle, untested; deep or CPU offline unsafe | veto while armed, `cpuhp` refuses offline | yes |

## 4. Patches

See `patches/suspend/README.md`.

## 5. On-phone test plan (lead)

See the end of `patches/suspend/README.md`.

## Tickets

- **T1 brcmfmac D3 timeout.** Capture with `brcmfmac.debug` PCIe bits; check whether the mailbox interrupt arrives (legacy INTx, MSI off). Done when `pm_test=devices` passes with the module loaded.
- **T2 deep sleep.** Port `exynos-pm` as a syscore for 2100 (table in section 2), `save_sleep` list or CMU `suspend_regs`, pinctrl `.suspend/.resume`, PCIe/USB/TMU restore, early-wake path; only then re-enable PSCI `SYSTEM_SUSPEND`. Large: more than one worker ticket; start with the save list generator.
- **T3 UFS hibern8 on resume.** Only if it recurs.
- **T4 `p3s_dp` suspend.** `suspend` callback calling `decon_shutdown()` and link power-down, or a PM notifier veto while a link is up.
- **T5 panfrost resume** with the staged bring-up, if `devices` fails on it.
- **T7 dead-man for `s2idle_loop()`.** Nothing recovers a hang there; consider an opt-in mode that keeps the watchdog running with a shorter alarm.
- **T6 artifact 44 finding 1** (reboot path calls firmware without the handshake) is still open.

## Build evidence

<build-host> only, worktree `src/wt-suspend` (branch `suspend`, tip in the table below), own output `build/suspend` (merged6 config plus the fragment,
no initramfs). `wt-merged6` diff still `05898105…`.

| Check | Result |
|---|---|
| `make W=1` on `psci.o`, `exynos-pmu.o`, `s6sy761.o`, `s2mps2x-acpm-regulator.o`, `s2mps23_acpm_key.o`, `rtc-s2mps23-acpm.o`, `kernel/power/` | no warning or error lines |
| `p3s` and `p3s-hs` DTBs, W=1, against merged6 | same 4 warnings (order and line numbers differ) |
| `make vmlinux` | no warning or error lines |
| `p3s_dpkms` with the diff | builds and links to `.ko`, W=1, no warnings (symbols from the merged6 `Module.symvers`) |
| `checkpatch.pl` | 0 errors; long lines in the omnipha code, `Co-Authored-By` form, short commit messages |

Compiled at the tip only, with the fragment config (`PM_DEBUG` was not set in merged6); patches were not built one by one.
0007 was added after the first round: `W=1` object and `vmlinux` clean.

Not built: full `Image`/modules, boot image. Leftovers on <build-host>: `build/suspend`, `build/susp-base`,
`refs/original/*` from a commit-message rewrite.

## Assumptions and weak points

- The 0002 conflicts were resolved by keeping both sides (#244 power-off code and their IRQ domain). Power-off,
  power key and regulator behaviour with it are untested; review this patch first.
- Their alarm was verified only while awake. Wake from s2idle by alarm, power key or USB has never been seen on
  any tree.
- 0006 enables a level-low touch IRQ even after a failed power-on; a dead chip holding the line low could storm.
- The vendor `exynos-powermode` node is DT only here; I saw no driver for it. **I**
- brcmfmac: the D3 timeout is taken from their log, not reproduced here.

Commits (tip first):

```
b17822f75 regulator: s2mps2x-acpm: keep power-off working with the PMIC IRQ domain
3c6aa5914 Input: s6sy761: recover on resume when the chip stayed powered
ad47435a8 soc: samsung: exynos-pmu: block sleep and CPU offline with the handshake armed
59837d30e firmware: psci: no SYSTEM_SUSPEND on Exynos 2100 for now
eebff41f4 arm64: configs: p3s: add a suspend debugging fragment
87d5fba39 p3s: PMIC IRQ domain and RTC alarm wake (from omnipha fix/suspend-148)
00ca6db4e p3s: merged6 uncommitted changes (DSI connector, charge-current clamp)
```
