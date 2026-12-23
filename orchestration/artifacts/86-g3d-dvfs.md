# 86. GPU DVFS through ACPM firmware (Panfrost devfreq scales PLL_G3D)

2026-12-23. **Built only, never booted.** Marks: **[V]** verified in source or build, **[I]** inferred, **[A]** assumed.
Branch `g3d-dvfs` (from `merged8` `8dbe2c459`), worktree `src/wt-g3d`, patches `patches/g3d-dvfs/0001..0004`.
Paths below are in `src/wt-g3d`.

## 1. Design
| Piece | Where | What |
|---|---|---|
| Clock `acpm_g3d_shader` | `drivers/clk/samsung/clk-acpm.c` (`exynos2100_acpm_clk_probe`, line 241) | Separate ops and probe in the in-tree ACPM clock driver. Only DVFS domain 11 is registered. Device name set in `exynos-acpm.c` `acpm_exynos2100` |
| Read-back | same, `recalc_rate` | the cached rate of `fout_g3d_pll`; `determine_rate` and the post-request poll call `clk_get_rate()` on the PLL first, which reads the hardware (`CLK_GET_RATE_NOCACHE`, `clk.h:296-298`). `recalc_rate` must not call it: that recalculates all PLL descendants, this clock included (`clk.c` `__clk_recalc_rates`), and would recurse [V]. No `FREQ_GET` |
| Parent | same | `gout_g3d_gpu_clk_stacks`, **without** `CLK_SET_RATE_PARENT`: enables propagate to the shader gate, rate requests never reach the shader mux or switch divider [V] |
| Switch gate | same | `gout_cmu_g3d_switch` enabled from probe; left on after a failure |
| Rounding and cap | `determine_rate` | only 130, 221, 312 MHz can ever be sent |
| DT | `exynos2100.dtsi` | `acpm_ipc` gets `#clock-cells = <1>` and clocks `g3d_pll`, `g3d_switch`; GPU `"gpu"` clock is `<&acpm_ipc CLK_ACPM_G3D_SHADER>` |
| OPPs | same, line 211 | 130/221/312 enabled, 403-858 listed with `status = "disabled"`, no `opp-microvolt`. The four divider OPPs (82.875-110.5) are gone |
| Regulator | `exynos2100-p3s.dts` | `mali-supply` and the `vdd_g3d` `regulator-fixed` node removed |
| Panfrost | `panfrost_devfreq.c`, `panfrost_device.c`, `panfrost_drv.c` | section 3; Exynos 2100 only |
| Config | `p3s_rescue_defconfig` | `CONFIG_EXYNOS_ACPM_CLK=y` (without it the GPU probe defers for ever) |

Why the regulator went: the firmware owns BUCK1 (it read 512.5 mV at boot and 537.5/556.25 mV after requests, artifact 76
section 11), so a fixed "800 mV" supply was false, and with a supply registered OPPs without voltages are not usable [A: the
OPP code was only partly read]. Without `mali-supply`, the OPP core skips the regulator and Panfrost gets a dummy one [I];
expect a "dummy regulator" warning.

The `gpu` node points at the new clock directly. CMU_G3D is unchanged.

Cooling: three available OPPs give states 0-2 (disabled nodes are not added [I]). The p3s maps (`0 1`, `1 2`,
`2 THERMAL_NO_LIMIT`, `exynos2100-p3s.dts` gpu-thermal) stay valid and unchanged: 70 C caps at 221, 80 C and above allow down
to 130. The old lowest state was 82.875 MHz; the floor is now 130 MHz.

## 2. Firmware messages
| Message | Channel | Words | When |
|---|---|---|---|
| DVFS `FREQ_REQ` | ACPM 0 | 11, kHz (130000/221000/312000), 0, ktime ms | devfreq changes OPP with the GPU powered (simple_ondemand, every 50 ms poll at most; min/max writes; cooling) |
| same | | | runtime resume, if the last rate is above 130: 130000 then that rate |
| same, 130000 | | | system suspend and reboot, if above 130 |
| same, 130000, once | | | after a request that was answered but the PLL did not reach within 50 ms |

No `FREQ_GET`, no PMIC access for the GPU, no `SET_INIT_FREQ` or margin message. Nothing at boot: the initial OPP equals the
PLL rate, so `clk_set_rate()` is a no-op [I]. The kernel writes no CMU register for the rate.

## 3. Behaviour
| Case | Behaviour |
|---|---|
| GPU runtime suspended, devfreq still calls in (cooling, QoS) | `pm_runtime_get_if_active()` returns 0: nothing sent, last rate reported; the next poll after resume applies it. Vendor sends nothing to a powered-down GPU (artifact 76 section 4) [V] |
| Runtime suspend/resume | **Unknown** whether rate and rail survive: there is no local vendor checkout (artifact 59 fetched single files) and nothing read covers it. PLL_G3D is in CMU_TOP, outside the GPU domain, so the PLL should stay [I]. `panfrost_devfreq_resume()` re-requests: CCF drops a same-rate request, so it asks for 130 and then the last rate. At 130 nothing is sent |
| Default runtime PM | `pm_runtime_forbid()` at stage 4 (`panfrost_drv.c` `exynos2100_gpu_run_stage`) [V]: the GPU does not runtime suspend unless `power/control` is set to `auto`, so the row above is off the default path. With `auto` and the 50 ms autosuspend it could send many pairs a second; untried |
| System suspend, reboot | back to 130, further devfreq requests blocked until resume. CMU_TOP state across sleep is unknown [A] |
| Request timeout or send error | latch, one `dev_err`, nothing more is ever sent |
| Answered but PLL wrong | latch, one `dev_err`, one request for 130 |
| After the latch | `determine_rate` returns the PLL reading, so every `clk_set_rate` is a successful no-op: no retry, no devfreq error spam. devfreq then reports the real rate. Reboot to clear |

CCF ignores the return value of `set_rate`, so the first failure is visible only in the clock driver's message.

Differences from the experimental module: no BUCK1 check, no 70 C refusal (cooling handles it), no CMU busy-bit pre-checks.
**Do not load `exynos2100-acpm-g3d.ko` on this kernel.**

## 4. Build [V]
<build-host>, `O=build/g3d` (config of `v103-merged8a-hs` plus `EXYNOS_ACPM_CLK=y`), baseline `O=build/g3d-base` from `wt-merged8`.
`W=1` on `drivers/clk/samsung/`, `drivers/firmware/samsung/`, `drivers/gpu/drm/panfrost/`, both p3s DTBs: rc 0 both, 6 warning
lines both, same set. `checkpatch --strict --no-signoff`: 0 errors, 0 checks; the only warnings are the `Co-Authored-By` form. No `Signed-off-by` (not added for the owner).

Not done: full `Image`/modules build, `dtbs_check`, binding YAML update for `#clock-cells`/`clocks` on the ACPM node.

## 5. Unproven
- Boot with the new DT links: GPU depends on `acpm_ipc`, `acpm_ipc` on `cmu_top` (fw_devlink). If that goes wrong, **all** ACPM
  users (PMIC, thermal, cpufreq) may not probe. Test boot with a known-good image ready.
- Frequent and downward requests. By hand, only 130 -> 221 -> 312 upwards, 30-45 s each. The governor can switch many times a
  second.
- Requests while the GPU is rendering at changing rates; any level above 130 under real load; cooling; suspend; reboot path;
  the failure path (never exercised).
- A timeout still kills every ACPM service until reboot; the latch only stops the GPU adding to it.
- The request holds the clock prepare lock (ACPM is polled): normally a few ms, on a timeout much longer.
- PLL read-back shows the PLL setting, not measured GPU cycles.

## 6. Phone test plan (not run)
Fresh boot, fan on, DP unplugged, watchdog armed (artifact 62 section 7), `dmesg -w` over ssh or serial.

```sh
F=/sys/class/devfreq/18500000.gpu
T=$(dirname $(grep -l gpu-thermal /sys/class/thermal/thermal_zone*/type))/temp
C=/sys/kernel/debug/clk
```

1. **Before GPU opt-in.** `dmesg | grep -iE 'acpm|G3D|defer'`; cpufreq and thermal zones work; `cat $C/acpm_g3d_shader/clk_rate`
   = 130000000; `$C/gout_cmu_g3d_switch/clk_enable_count` = 1. Stop on any ACPM or probe error.
2. **Opt in and pin at once:** `p3s-gpu-init --target 4; echo 130000000 > $F/max_freq`. The session may already load the GPU
   in between, so 221/312 can be requested before the pin; to avoid that, stop the session first.
   `cat $F/available_frequencies` = `130000000 221000000 312000000`. `cat $F/cur_freq` = 130000000.
3. **Benchmark at 130** (min = max = 130000000), as the session user in the running session:
   `/usr/local/bin/mesa-g78-env glmark2-es2-wayland -b build -b shading`, run twice. Log score and `$T`. Check the renderer line
   says Mali-G78, not llvmpipe.
4. **221:** `echo 221000000 > $F/max_freq; echo 221000000 > $F/min_freq`. Check `cur_freq`, `clk_rate` of `acpm_g3d_shader`
   and `fout_g3d_pll` (all 221000000). Same benchmark.
5. **312:** same with 312000000. Compare with step 3: expect up to 2.4x, less if memory bound [A].
6. **Way down:** `echo 130000000 > $F/min_freq; echo 130000000 > $F/max_freq`; check all three rates.
7. **Free scaling:** `echo 130000000 > $F/min_freq; echo 312000000 > $F/max_freq`. 10 min desktop use, then a benchmark;
   `cat $F/trans_stat` shows the OPPs used and the number of changes.
8. **Runtime resume (separate, optional):** by default the GPU never suspends. `echo auto >
   /sys/bus/platform/devices/18500000.gpu/power/control` at pinned 221, idle, use again: rate still 221, no faults; then `on`.
9. Reboot while at 312 under load; after boot the PLL reads 130. Suspend only in a later session.

**Temperature:** note the baseline; the earlier runs reached 49 C. Stop loading above 65 C for the manual steps (pinned
`min_freq` overrides cooling, so the 70 C trip does not lower the rate while pinned). In free scaling stop at 75 C, or if
passive cooling at 70 C does not bring `cur_freq` down.
**Stop and reboot:** `G3D:` error line, any ACPM `Timeout!` or `RX front` message, panfrost fault / job timeout / GPU reset,
corruption, hang, `dvfs failed`.
