# 76. `exynos2100-acpm-g3d`: GPU frequency by ACPM request

2026-12-23. **Built only. Nothing was run on the phone.** Marks: **[V]** verified in source or build, **[I]** inferred, **[A]** assumed.

`V/` = github.com/exy2100/android_kernel_samsung_universal2100 at `34237952ad8c476c274856c997f7c6e4e92a9946`.
`S/` = `src/wt-merged7`. `SDT` = DTB carved from `stock/HZC2-XSA/vendor_boot.img`, decompiled with `dtc`.

## 1. Main risk: the rail voltage is not proven
The module sends a frequency only. **That the firmware raises BUCK1 (`vdd_g3d`) with it is [I].** If it does not, the GPU runs
at 221 MHz or more on the 130 MHz boot voltage: hangs, faults, corruption.

| Evidence that firmware owns the voltage | Mark |
|---|---|
| Vendor sets the GPU clock only with `cal_dfs_set_rate()` (`V/drivers/gpu/arm/exynos/backend/gpexbe_clock.c:80`), which for an ACPM id only sends the message (`V/drivers/soc/samsung/cal-if/cal-if.c:68-85`, `acpm_dvfs.c:20-45`) | V |
| The vendor `mali` node has no regulator supply (`V/arch/arm64/boot/dts/exynos/vendor/exynos2100-gpu.dtsi:14-104`) | V |
| The rate/volt map per domain lives in APM SRAM, `struct rate_volt {rate:24; volt:8}` (`cal-if/fvmap.h:43-46`), read by the kernel only to report it (`fvmap.c:394-438`), in 6250 uV steps (`fvmap.c:18`); margins are sent to firmware as `MARGIN_REQ` (`acpm_dvfs.c:103-119`). G3D is one of those domains (`cal-if/exynos2100/acpm_dvfs_exynos2100.h:14,38`) | V |
| Therefore the APM firmware applies the voltage from that map on a `FREQ_REQ` | **I** |
| Same firmware accepts our CPU requests and they work at higher rates (artifact 62) | V for CPU, I that G3D behaves alike |

The module reads BUCK1 before and after, so the first 221 MHz request tests this. The required voltage per level was **not**
obtained (it is in the SRAM map; no walker was written). "BUCK1 did not fall" is weaker than "BUCK1 is high enough".

## 2. Frequency table
Accepted values (kHz): 130000, 221000, 312000, 403000, 494000, 585000, 676000, 767000, 858000. Sources [V]:
`V/.../vendor/exynos2100-gpu.dtsi:35-43`; PLL M/P/S `V/drivers/soc/samsung/cal-if/exynos2100/cmucal-node.c:13-24` (also 100 MHz,
not offered); stock `SDT` `gpu_dvfs_table` (same nine rows; artifact 70 section 2). ACPM id 11: `g3d_cmu_cal_id = <0xb04000b>`
(`SDT`), `gpu.dtsi:23`. Rate = 26000 x M / (P << S) kHz.

`max_khz` (load time, 0444) defaults to 260000, so only 130000 and 221000 are accepted until reloaded with a higher cap.

## 3. Every firmware message the module can send
| Message | Channel | Words | When |
|---|---|---|---|
| DVFS `FREQ_REQ` | ACPM 0 (`dvfs_chan`) | `[0]`=11, `[1]`=kHz, `[2]`=0, `[3]`=ktime ms | write to `set_khz`; restore to 130000 after a failed check, and on suspend, reboot, rmmod if raised |
| DVFS `FREQ_GET` | ACPM 0 | `[0]`=11, `[2]`=1, `[3]`=ktime ms | each read of `get` |
| PMIC read | ACPM 2 | type 1, reg `0x1E` (B1M_OUT1), speedy 0 | each read of `buck1`; before and after each `set_khz` request |

Sources: `S/drivers/firmware/samsung/exynos-acpm-dvfs.c`, `exynos-acpm-pmic.c:70-88` [V]. No PMIC write, `SET_INIT_FREQ`,
`MARGIN_REQ` or `POLICY_REQ`. No CMU write. Loading sends nothing (obtaining the ACPM handle sends no message [I]).

Vendor uses channel 5 for DVFS (`SDT` `acpm_dvfs`); our CPU driver uses 0 and artifact 62 records that 5 never drains. Whether
id 11 is accepted on 0 is untested.

BUCK1 decode is uV = 300000 + reg x 6250 (artifact 70 T1, non-EVT0 PMIC). The EVT revision was not checked [A]; if the first
`buck1` value is outside 450000-1300000 uV (stock DT limits), stop.

## 4. Behaviour
| Point | Behaviour |
|---|---|
| Read-back | CMU_TOP registers, same method as MIF: `PLL_CON3_PLL_G3D` 0x1a33010c (enable, stable, M, P, S), `PLL_CON0` 0x100 bit 4 and shader mux 0x1044 bit 0. Measured = PLL rate only if both muxes select PLL_G3D, else 0. `FREQ_GET` is shown but may be the stale boot value. This is configuration read-back, not a cycle count; CMU_G3D (inside the power domain) is not read, its path is 1:1 in our driver [I] |
| Preconditions for a request | GPU devfreq `min_freq` >= 130000000; GPU runtime active; measured = last request (130000 the first time); for a raise gpu-thermal < 70 C; BUCK1 readable. Otherwise refused, nothing sent |
| Power domain | **Refused, not woken**, as the vendor sends nothing to a powered-down GPU (`V/drivers/gpu/arm/exynos/frontend/gpex_clock.c:234` for IFPO, `:365-377` "can't control clock and voltage in power off"). `pm_runtime_get_if_active()`; the reference is kept while above 130000, so the GPU stays powered until the boot rate is back |
| Failed check | measured != requested, or BUCK1 lower or unreadable after a raise: one 130000 request, verified on the PLL, then latched (`failed`), no more requests. A failed restore logs `restore FAILED ... reboot` and keeps the GPU powered |
| Send error or timeout | latched, nothing more sent, GPU stays powered. Reboot |
| Going down | `set_khz` 130000 while raised is always allowed, even if cooling moved the mux |

Not handled: panic and watchdog reset (nothing restores; a warm reset is assumed to reinitialise the PLL [A]); unbinding
Panfrost while raised (do not). No periodic check.

## 5. Panfrost devfreq
- Panfrost believes the clock is 82.875-130 MHz. Its OPPs act on the shader mux: 130 selects PLL_G3D, the three lower ones the
  SHARED4 divider (`S/drivers/clk/samsung/clk-exynos2100.c:257-264, 325-327`; `exynos2100.dtsi:206-235`) [V]. So after a request
  its "130" is whatever the firmware set, and its lower OPPs bypass the firmware's rate.
- **Required: `min_freq` = `max_freq` = 130000000 before any request** (and until back at 130). Linux never retunes PLL_G3D (no
  rate table) [V], and CCF keeps reporting the cached 130 MHz, so Panfrost has no reason to write [I].
- Thermal cooling overrides `min_freq`: at 70 C the cooling map may cap to 110.5 MHz, which moves the mux to the divider
  It is **[A]** that this still brakes: each firmware DVFS domain carries mux and divider members
  (`V/drivers/soc/samsung/cal-if/fvmap.h:8-30`, `fvmap.c` `fvmap_copy_from_sram`), so a request may rewrite the switch divider
  (0x1868) or switch mux (0x1108). The clock framework trusts its cached values, so the "82-110 MHz" OPPs could then run at
  another rate at the raised voltage. On cooling down the mux returns to the raised PLL, without any check by the
  module. The 70 C limit applies only when raising.
- Whether the firmware itself touches the shader mux on a request is unknown. If it leaves it off PLL_G3D, the check reports 0
  and restores.
- Permanent integration needs artifact 70's T3 (a clock provider Panfrost drives), not this module.

## 6. Build [V]
| Item | Value |
|---|---|
| Source | `drivers-oot/g3d-acpm/` |
| Module, checksum, log | `out/extmods-g3d/{exynos2100-acpm-g3d.ko,SHA256SUMS,build.log}` |
| sha256 | `ebc9e8ea94bea7bb503cc00a3432f3e7483a3d1ce79c2ed011fc901255c57e49` |
| Tree | <build-host> `build/v103-merged7a-hs` (built from `689dd2807`). <build-host>'s source worktree is now at `67b3aa22f`, which differs only in `exynos2100-p3s.dts` |
| `W=1` | rc 0, 0 warnings, modpost clean |
| vermagic | `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` |
| `this_module` | 0x480, as `s3c2410_wdt.ko` of the same build (refuses on merged7m and older) |
| `checkpatch --strict` | 0 errors, 0 warnings, 0 checks |

The module has no alias, so it is never autoloaded. Keep it outside `/usr/lib/modules` and `insmod` it by path.

## 7. On-phone test ladder (lead; not run)
Stop at the first unexpected result. Needs a merged7 kernel, GPU opted in (`p3s-gpu-init --target 4`), fan on, DP unplugged,
`dmesg -w` over ssh or serial, watchdog armed (artifact 62 section 7 step 1), no package installs. `sync` before every write.

```sh
G=/sys/bus/platform/devices/18500000.gpu
F=/sys/class/devfreq/18500000.gpu
D=/sys/kernel/debug/exynos2100-acpm-g3d
T=$(dirname $(grep -l gpu-thermal /sys/class/thermal/thermal_zone*/type))/temp
```

0. **Baseline** (do after step 1, so it is pinned at 130). 10 min idle, log `$T`. `glmark2-es2-wayland -b build -b shading` (or `kmscube` 5 min): record score/FPS and peak temperature.
1. **Pin.** `echo on > $G/power/control; echo 130000000 > $F/min_freq; echo 130000000 > $F/max_freq`.
2. **Load.** `insmod exynos2100-acpm-g3d.ko`. Expect `loaded, nothing requested`. `cat $D/get`: `requested_khz: 0`,
   `measured_shader_khz: 130000`, `pll_g3d_khz: 130000`. `cat $D/buck1`: record (plausible 0.45-1.3 V).
   Record `switch_div` too.
   **Stop** if measured is not 130000 or BUCK1 is implausible. (`get` already sends one `FREQ_GET`.)
3. **Same rate.** `sync; echo 130000 > $D/set_khz`. Expect success, readback 130000, BUCK1 about unchanged.
   A pass does not show that id 11 is accepted: the PLL was already at 130.
   **Stop** on any `Timeout!`, error, or `failed: 1`.
4. **One step.** `sync; echo 221000 > $D/set_khz`. Expect measured 221000. Compare the two BUCK1 lines in `dmesg`.
   If it reads 130000, the firmware ignored id 11 on channel 0 or needs `SET_INIT_FREQ`; the module latches. A separate session
   may try `dvfs_chan=5`, where a timeout is expected (artifact 62).
   **Stop** if `switch_div` differs from step 2.
   **Go on only if BUCK1 rose.** If it is unchanged, the voltage claim is unproven: `echo 130000 > $D/set_khz` at once and
   stop until the required voltage for 221 is read from the SRAM map. No load in that case.
5. **Light load at 221.** `kmscube` 30 s, check `dmesg`; then 5 min; then the step 0 benchmark. Expect up to about 1.7x the
   score (less if memory bound) [A], no corruption. Log `$T` every 10 s.
6. `sync; echo 130000 > $D/set_khz`: readback 130000, BUCK1 back near step 2, `gpu_held: 0`.
7. **Only after all of the above, one session per level:** `rmmod`, `insmod ... max_khz=312000`, repeat 2-6 going 130 -> 221 -> 312;
   then the same with 403000.
   Do not pass 403 MHz without the per-level voltages and a `critical` thermal trip (artifact 70 section 3).
8. **Unload.** `rmmod exynos2100_acpm_g3d`, then restore `min_freq` 82875000 (it may need `max_freq` first) and `power/control auto`.

**Stop and reboot:** any ACPM timeout; `failed: 1` or `restore FAILED`; panfrost fault, job timeout or GPU reset; rendering
corruption; BUCK1 lower than before a raise; hang.

**While raised, write 130000 and end the session** if `$T` >= 65000 (below the 70 C trip, where cooling starts moving the mux), or
if `get` shows `measured_shader_khz: 0` with a sane `pll_g3d_khz` (cooling moved the mux).
**Set 130000 before any suspend test.**

## 8. Not checked
Firmware acceptance of id 11 and channel 0; need for `SET_INIT_FREQ`; live BUCK1 and EVT revision; per-level voltages; mux
state after a firmware switch; whether the shader clock really follows the PLL (no cycle counter used). The module's logic has
had no runtime test of any kind.

## 9. Phone result, 2026-12-23 (merged7a, fan on, DP unplugged)
- Steps 1-3 pass: pinned 130 MHz, `loaded, nothing requested`, `measured_shader_khz 130000`, `switch_div 0x7`,
  BUCK1 `reg 0x22 = 512500 uV`; `set_khz 130000` returned 0 with nothing changed.
- Step 4 (`set_khz 221000`) FAILED: write returned `-ETIME`, `request_result -62`. From then on EVERY ACPM request
  timed out on all channels (`Timeout! ch:0`, `ch:2`, then `RX front can not keep up with TX front`): cpufreq
  changes failed (-62/-110), thermal zone reads timed out, the BUCK1 read timed out. The APM firmware did not
  recover within 20 s; the phone was rebooted and came back clean.
- State read after the failure: `switch_div 0x00010002` (was `0x7`: divider now /3 = 221 MHz, bit 16 set),
  `shader_mux 0`, `pll_con0 0x10`, `pll_con3 0xa0500203`, PLL still 130 MHz.
  Reading [I]: the firmware started the change (programmed the switch divider) and then hung, most likely waiting
  on something Linux owns or has gated (divider busy bit 16 never clearing because the switch clock parent/gate is
  off, or the voltage step on a rail it cannot reach).
- Do NOT repeat step 4 as is. Next: find what the vendor kernel does before the first id-11 request
  (`SET_INIT_FREQ`, margin tables, enabling `dout_cmu_g3d_switch`/its gate in CMU_TOP) and why bit 16 stays set.
- Log: `dp/results/g3d-221-timeout-2026-12-23.dmesg`.

## 10. v2: switch gate held, `div_test` (2026-12-23; built only, never loaded)
Marks: **[V]** verified in source or build, **[I]** inferred, **[A]** assumed. Cause analysis: artifact 80.

Phone reading reported by the orchestrator (not read by the author of v2), pinned at 130: `gout_cmu_g3d_switch` enable count 0,
hardware state `N`, `dout_cmu_g3d_switch` 82875000. This fits artifact 80 section 1. It does not yet prove the stuck bit.

### Changes
| Change | Detail |
|---|---|
| Holds the gate | Load takes `CLK_GOUT_CMU_G3D_SWITCH` (62) from `samsung,exynos2100-cmu-top` with `of_clk_get_from_provider()`, prepared and enabled [V] |
| PLLs are not held | PLL_G3D and the shared PLLs have a `NULL` rate table, so they get `samsung_pll0822x_clk_min_ops`, which has no enable or disable (`clk-pll.c:1659-1662`, `clk-exynos2100.c:205-219`): CCF cannot switch them off [V]. Their enable and stable bits are only read |
| Pre-checks (every request, including restore, suspend, reboot, rmmod) | our reference held; `0x2074` bit 21 = 1, bit 20 = 1, bit 28 = 0; busy (bit 16) clear in `0x0100`, `0x1044`, `0x1108`, `0x1868`; the shared PLL behind the switch mux selection and PLL_G3D enabled and stable. Refused: `-EPERM`, nothing sent. The older checks (min_freq, GPU active, rate, temperature, BUCK1) are unchanged |
| `get` | Adds gate, divider, switch mux, shader mux, PLL_CON0/3, lock time (bit 16 and 28 each), gate held/CG_VAL/MANUAL/auto, divider busy, shared PLL CON3. Sends no `FREQ_GET` once `failed` |
| `regs` (new, 0400) | The same registers, no firmware message: use it after any failure |
| `div_test` (new, 0600) | `echo 1` runs, `cat` shows the result (also in dmesg) |
| Unload | Releases the gate, **except** after a failure or with a raised rate not restored: then it stays on until reboot (deliberate, artifact 80 section 5C) |

`div_test` refuses unless the pre-checks pass, `min_freq` >= 130 MHz, both muxes are on PLL_G3D at 130 MHz, no raised rate, not
`failed`. The divider output feeds only input 1 of the shader mux (`clk-exynos2100.c` `mout_cmu_g3d_shader_p`) [V], so it is
unused while pinned. It toggles between ratio fields 7 and 6 (82.875 / 94.7 MHz, both GPU OPPs), not the firmware's /3, so a mux
move by cooling during the test stays at a safe rate. Order: gate on (change, restore); our reference dropped (change, expect
busy stuck); reference taken again (expect busy clear); restore. Each poll is `readl_poll_timeout`, 10 ms, sleeping, interrupts
on. If a gate-on write sticks, the gate is not released. If bit 21 stays set after our release, the result is `inconclusive`.
A wrong final divider or gate latches `failed`. Not atomic against CCF: a Panfrost rate change in the same milliseconds is not
locked out [I, not expected while pinned].

### Every register write the module can now make
All in CMU_TOP (`0x1a330000`). The module itself writes only the divider; the others go through CCF.

| Register | Write | When |
|---|---|---|
| `0x2074` bit 21 | set | load; `div_test` (re-take) |
| `0x2074` bit 21 | clear | `div_test` (release); unload after a clean run, or a failed load |
| `0x1868` [2:0] | 6 or 7, then the original (other bits kept) | `div_test` only |

Firmware messages are those of section 3 (fewer: no `FREQ_GET` after failure). No PMIC write. What the firmware itself writes on a
request is not controlled by the module.

### After the divider step: what else could hang the firmware
| Later step (assumed sequence, [A]) | Linux side | Handled |
|---|---|---|
| Shader mux to the switch path and back | `0x1044` is a mux with no gate; needs both inputs running [I] | gate held; PLL_G3D and source PLL checked; busy checked |
| PLL_G3D relock | CCF cannot switch this PLL off (above) [V] | enable and stable bits checked |
| Switch mux reselect | firmware may pick another source | only the current source is checked; all shared PLLs are printed |
| Voltage (BUCK1) | p3s DTS has only a `regulator-fixed` `vdd_g3d`, which writes nothing to the PMIC [V] | nothing Linux gates found; BUCK1 read as before |
| CMU_G3D user muxes and dividers | inside the GPU power domain; not read by the module | GPU must be runtime active (unchanged) |

Unknowable from here: the firmware's real sequence and its timeouts; whether it waits on a clock or block outside this chain;
which switch source and PLL settings it picks; its PMIC write path; whether bit 16 is the busy bit of `0x0100` on this PLL mux
[I]; whether holding the gate is **sufficient** (artifact 80 section 3).

### Build [V]
| Item | Value |
|---|---|
| Module, checksum, log | `out/extmods-g3d-v2/{exynos2100-acpm-g3d.ko,SHA256SUMS,build.log}` |
| sha256 | `b685577f9cbb31d35fac37ddcde52f75a8e380cc978773f586eae5e8854cb406` |
| Tree | <build-host> `build/v103-merged7a-hs`, out-of-tree dir `build/ext-g3d-v2` |
| `W=1` | rc 0, 0 warnings |
| vermagic / `this_module` | `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` / 0x480, as `s3c2410_wdt.ko` |
| `checkpatch --strict` | 0 errors, 0 warnings, 0 checks |

No runtime test of any kind.

### Phone ladder v2 (replaces section 7; not run)
Fresh boot, watchdog armed, fan on, DP unplugged, `dmesg -w`, GPU opted in (`p3s-gpu-init --target 4`), `sync` before every write.
`G`, `F`, `D`, `T` as in section 7. Stop at the first unexpected result.

1. **Read only.** Pin (section 7 step 1). `cat /sys/kernel/debug/clk/gout_cmu_g3d_switch/clk_{enable,prepare}_count`: expect 0.
   **Stop** if not 0 (hypothesis in doubt).
2. **Load** (writes: gate on). `insmod`, then `cat $D/regs`: `gate_held: 1`, `gate_cg_val: 1`, `gate_manual: 1`, `gate_auto: 0`,
   all bit16 = 0, `shader_mux` bit 0 = 0, `pll_con0` bit 4 = 1, PLL_G3D still 130 (`pll_con3` as before, `0xa0500203`), ratio 7 [I].
   **Stop** on any difference.
3. **`div_test`** (no firmware message). `sync; echo 1 > $D/div_test; cat $D/div_test`. Expect: `gate on, change` cleared,
   `gate on, restore` cleared, `gate off, change` **STUCK** (`0x00010006`), `gate back on` cleared, `restore` cleared,
   `result: divider restored`. Then `cat $D/regs`: ratio as before, busy 0, gate on.
   **Stop, send no request** if: write error; `gate off` cleared (the cause is something else); `inconclusive`; a gate-on step
   STUCK; `result: FAILED` (reboot).
4. **Same rate.** `cat $D/get`, `cat $D/buck1` (record), `sync; echo 130000 > $D/set_khz`. **Stop** on any error, `Timeout!`,
   `not sent`.
5. **One request at 221.** `sync; echo 221000 > $D/set_khz`, then `cat $D/regs; cat $D/buck1; cat $D/get`. Expect measured 221000,
   divider busy 0. A changed divider ratio (the firmware wrote 2 last time) is **expected**, not a stop. Continue to load tests
   only if BUCK1 rose (section 7 step 4); if unchanged, write 130000 at once.
   **On a timeout:** do not retry and do not `rmmod`; `cat $D/regs` only, save dmesg, reboot. Divider busy 0 with shader mux 0
   means the gate was not the stop point (suspect the voltage step); busy 1 with the gate on means another missing input.
6. Light load and way down as section 7 steps 5-6. Higher levels only as section 7 step 7, in a later session.
7. **End:** `echo 130000 > $D/set_khz`, keep `min_freq = 130000000`, **reboot**. Do not unpin first: the firmware changes the
   divider behind CCF, so "82.875 MHz" could run faster than CCF believes on the boot voltage [I].

Stop and reboot conditions of section 7 still apply.

## 11. Phone result of the v2 ladder, 2026-12-23 (merged8a, fan on, DP unplugged, Denial running)
- Step 1: `gout_cmu_g3d_switch` enable and prepare counts 0 with the GPU pinned at 130 MHz. [V]
- Step 2: load: `switch_gate 0x00300000`, `gate_held 1`, `gate_cg_val 1`, `gate_manual 1`, `gate_auto 0`, all busy 0,
  `pll_con3 0xa0500203`, `switch_div 0x7`. [V]
- Step 3 `div_test`: gate on: change and restore cleared; **gate off: `0x00010006`, busy STUCK**; gate back on:
  cleared; restore cleared; `result: divider restored`. The cause of the firmware hang in section 9 is proven. [V]
- Step 4: `set_khz 130000` rc 0.
- Step 5: `set_khz 221000` rc 0: `measured_shader_khz 221000`, `pll_g3d_khz 221000`, `pll_con3 0xa0440202`,
  `switch_div 0x2` (firmware leaves /3), BUCK1 `0x22 = 512500 uV` -> `0x26 = 537500 uV`. No ACPM timeout.
  **The firmware does set the GPU rail.** [V]
- 45 s at 221 MHz under Denial: no panfrost fault, gpu-thermal 49 C.
- Second session (`max_khz=312000`): 130 -> 221 -> 312: `measured 312000`, `pll_con3 0xa0300201`,
  BUCK1 `0x29 = 556250 uV`, no timeout, 30 s under Denial without faults, 49 C.
- Not done: any benchmark, load test, levels above 312 MHz, the way back down under load, cooling interaction.

## 12. Benchmark, 2026-12-23 (merged8a, module v2, fan on, DP unplugged)
`mesa-g78-env glmark2-es2-wayland --off-screen -s 1280x720 -b build:duration=5 -b shading:duration=5 -b texture:duration=5`,
renderer `Mali-G78 MC14 (Panfrost)`:

| GPU clock | build | shading | texture | Score |
|---|---|---|---|---|
| 130 MHz | 1228 FPS | 943 FPS | 1650 FPS | 1272 |
| 312 MHz | 2344 FPS | 1770 FPS | 3098 FPS | 2403 |

1.89x for 2.4x the clock. No ACPM timeout, no panfrost fault; CPU zones 57-59 C after the runs. One run each, 5 s
per scene: not a sustained-load test.
