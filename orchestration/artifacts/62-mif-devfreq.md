# 62. MIF (memory interface) frequency scaling for p3s

**Nothing here was run on the phone.** Compiled only. Labels: **[V]** verified in source, **[I]** inferred, **[A]** assumed.

`V/` = https://github.com/exy2100/android_kernel_samsung_universal2100 at `34237952ad8c476c274856c997f7c6e4e92a9946` (fetched 2026-12-23).
`O/` = `src/wt-water` (merged5 source, branch `typec-water`, `07f5db54a`).

## 1. Bottom line
- A vendor MIF change is **one ACPM mailbox request** to the APM firmware; the kernel writes no clock or DRAM register [V].
  Our kernel already sends that request for the CPU clusters, so only the clock id differs (MIF 0).
- **The hypothesis (MIF sits at 3172 MHz) is still unmeasured.** Step 1 of section 7 settles it without changing anything.
- Delivered: a read-only probe module and an off-by-default devfreq module. Both build with the running vermagic.

| Output | Path |
|---|---|
| Patch (branch `mif-devfreq`, laptop worktree `src/wt-mif`, `2a71339f8`) | `patches/mif-devfreq/0001-PM-devfreq-add-experimental-Exynos-2100-MIF-scaling-.patch` |
| Modules, `SHA256SUMS`, build logs | `out/extmods-mif/{exynos2100-acpm-mif.ko,p3s_clkpeek.ko}` |
| Probe source | `diag/p3s_clkpeek/` |

The modules were built on <build-host> (`s21Ultra/mif/`) against `build/v103-merged5-hs`, `W=1`, 0 warnings; `checkpatch --strict` on the
driver file is clean. On the patch it reports a missing `Signed-off-by`, the Co-Authored-By form and a short Kconfig help.
The branch is not on <build-host>. No in-tree build with the new Kconfig symbol was run.

## 2. Mechanism

### Vendor
| Step | Evidence [V] |
|---|---|
| devfreq target calls `cal_dfs_set_rate(dfs_id, kHz)` | `V/drivers/devfreq/exynos/exynos-devfreq.c` `exynos_devfreq_set_freq` (about l.567-595) |
| ACPM clock ids go to `exynos_acpm_set_rate(GET_IDX(id), rate)`; `GET_IDX` = low 16 bits | `V/drivers/soc/samsung/cal-if/cal-if.c:68-85`, `cmucal.h:237-240` |
| Message: `cmd[0]`=id, `[1]`=kHz, `[2]`=`FREQ_REQ` 0, `[3]`=0, response awaited. `FREQ_GET` 1, `MARGIN_REQ` 2, `POLICY_REQ` 4 | `cal-if/acpm_dvfs.c:22-48`, `acpm_dvfs.h` |
| Ids in order: MIF 0, INT 1, CPUCL0 2, CPUCL1 3, CPUCL2 4, NPU 5, DSU 6, DISP 7, AUD 8, CP_CPU 9, CP 10, G3D 11, INTCAM 12, CAM 13, CSIS 14, ISP 15, VPC 16, MFC0 17, MFC1 18, INTSCI 19 | `cal-if/exynos2100/acpm_dvfs_exynos2100.h` |
| At probe, for `use_acpm` domains: `SET_INIT_FREQ` (`[1]`=boot kHz, `[2]`=`DATA_INIT` 5, `[3]`=3) | `exynos-devfreq.c:674`, `acpm_dvfs.c:52-74`, `exynos-devfreq.h:24` |
| No `bts_update`, `update_fvp` or `skew` on the MIF node, so no BTS call or constraint table upload around a switch | `vendor/exynos2100-devfreq.dtsi`; same in the stock DTB (artifact 31 copy, l.19320-19340) |
| Firmware can ask the kernel for a MIF floor (notify callback into `PM_QOS_BUS_THROUGHPUT`) | `acpm_dvfs.c` `acpm_noti_mif_callback`; node `exynos-acpm-dvfs`, channel 5 |
| The DVFS manager sends `POLICY_REQ` to the firmware when a MIF/INT **maximum** changes | `V/drivers/soc/samsung/exynos-dm.c` about l.840-860; `dm.dtsi` `policy_use` |

DISP's `dfs_id` 0xb040007 is also an ACPM id (7). `use_acpm` only gates `SET_INIT_FREQ` and suspend, which corrects the reading in artifact 59.

### Ours
| Piece | Evidence [V] |
|---|---|
| `acpm_dvfs_set_rate`: `[0]`=id, `[1]`=kHz, `[2]`=0, `[3]`=ktime ms; `acpm_do_xfer()` polls up to 100 ms for the reply (`-ETIME` otherwise), only its payload is dropped | `O/drivers/firmware/samsung/exynos-acpm-dvfs.c`, `exynos-acpm.c` `acpm_do_xfer` |
| CPU cpufreq (unboundsrv 0002, `=m`) uses ids 2,3,4 on **channel 0**; channel 5 never drains; `FREQ_GET` keeps returning the boot value (its header comment, "measured") | `O/drivers/cpufreq/exynos2100-acpm-cpufreq.c` |
| ACPM node `samsung,exynos2100-acpm-ipc`, forced polling, 100 ms timeout; `devm_acpm_get_by_node` exported | `O/drivers/firmware/samsung/exynos-acpm.c:932-945,902` |
| `clk-exynos2100.c` covers CMU_TOP (incl. `PLL_SHARED_MIF`), not CMU_MIF | `O/drivers/clk/samsung/clk-exynos2100.c` |
| No MIF/INT driver; governors built in: `simple_ondemand` only | merged5 `.config` |

## 3. Tables

### MIF levels (PLL table: `cmucal-node.c` `pll_mif_main_rate_table`, sub identical in the rows checked; MIF = PLL/2)
| kHz | M/P/S | In driver |
|---|---|---|
| 3172000 | 366/3/0 | yes (boot) |
| 2730000 | 315/3/0 | yes |
| 2535000 | 390/4/0 | yes |
| 2288000 | 264/3/0 | yes |
| 2028000 | 234/3/0 | yes |
| 1716000 | 198/3/0 | yes (attested by the PLL table only) |
| 1539000 | 592/5/1 | decode only |
| 1352000 | 312/3/1 | yes (hard floor) |
| 1014000, 845000, 676000, 546000, 421000 | 234/3/1, 195/3/1, 156/3/1, 252/3/2, 259/4/2 | decode only |

The levels firmware accepts come from ECT, which was not read [I]. Stock DT: initial = max = 3172000, min 421000 [V].

### Other domains (stock initial / min / max kHz [V])
INT 800000 / 80000 / 800000 (suspend 80000); DISP 663000 / 50000 / 663000; INTCAM, CAM, CSIS, ISP 620000 / 620000 / 690000;
NPU 100000 / 100000 / 1352000; VPC same; MFC0 50000 / 50000 / 715000; AUD 148000 / 99000 / 1180000.

### Constraints on MIF
| Source | Floor | Handling |
|---|---|---|
| DM table CPUCL1 and CPUCL2 (`vendor/exynos2100-cpu.dtsi` `med_mif_perf`, `big_mif_perf`): 2080/2184 MHz -> 2288; 2288/2392 -> 2535; 2496/2600 -> 2730; >=2704 -> 3172 | our tables stop at 2080, so **2288** | cpufreq transition notifier: raise on PRECHANGE, release 500 ms after |
| DM table CPUCL0: all zero | none | - |
| DP on: 1352; pixel clock >= 500 MHz: 1794 (next level 2028) (`dpu30/bts.c` L988-1012, artifact 59) | 1352 / 2028 | 1352 is the hard floor; for >=500 MHz set `target_khz` >= 2028000 by hand |
| DSI panel WQHD high fps: 546 | below the hard floor | - |
| Vendor QoS users not ported: DPU BTS, UFS perf, Mali, MFC, NPU, scaler, cpif, thermal, booster (code search in the Flop tree) | varies | hard floor; only UFS, GPU (130 MHz here) and display run on our kernel [I] |

DSU constraints (CPU -> DSU) do not involve MIF.
The CPU constraint comes from tables named `*_perf` and marked `dynamic-disable`; it looks like a performance rule, not a
hardware requirement [I]. It is honoured anyway.

## 4. Design (implemented)
- `exynos2100-acpm-mif`: platform + devfreq device, same ACPM handle and channel 0 as cpufreq, clock id 0.
- **Not a load governor.** There is no PPMU load source. `get_dev_status` reports idle so `simple_ondemand` passes the lower
  bound to `target()`. Level = max(`target_khz`, devfreq `min_freq`), capped by `max_freq`, then raised to the CPU floor, rounded up to a
  level, never below 1352000. devfreq `min_freq`/`max_freq` are in **Hz**; `target_khz` in kHz.
- **Off by default.** With `enable` never set, loading sends no ACPM message. `target_khz` defaults to 3172000, so the first
  enable only re-requests the boot rate.
- Every request is logged, then (`verify=Y`) read back 20 ms later from CMU_MIF. A lower or undecodable rate sends one 3172000
  request and latches the driver off; a send error or timeout latches it with no further request. Reboot to clear. `enable` is refused unless the registers decode to 3172000 before the first request.
- `enable=0`, reboot and `rmmod` request 3172000 again (not after a latched failure, a panic or a watchdog reset). devfreq takes its limits from
  OPPs the driver adds itself.
- A raise for the CPU floor waits for the firmware reply plus the 20 ms verify sleep inside that cpufreq transition.
  Whether the reply means the DRAM switch has finished is unknown [A].
- `enable` is refused unless the mid and prime cpufreq policies exist. Do not unload the cpufreq module while enabled.
- Not done: `SET_INIT_FREQ` (the mainline handle cannot send it; believed unnecessary because CPU requests work without
  [A]), firmware floor requests (channel 5), `POLICY_REQ`, suspend handling (**set `enable=0` before any suspend**).

### INT (design only, not implemented)
Same message, id 1, values seen in stock DT and QoS requests: 800, 534, 400, 200, 133, 80 MHz; this is not a verified level table [I]. Keep a floor of 400 MHz with DP on (DP asks 200 or 400,
534 from 500 MHz pixel clock). There is no single INT register to verify against; only `FREQ_GET`, which may return the boot
value. Do it only after MIF has proved out and its gain is known.

## 5. Risks, ranked
1. **A MIF switch can hang the phone instantly** or corrupt memory and storage. `sync` before each step; no package installs
   or writes during the first runs. The watchdog recovers a hang, not corruption.
2. **Prerequisites unknown:** `SET_INIT_FREQ`, DRAM training state for each level, ECT levels differing from the PLL table [A].
3. **CMU_MIF reads may be blocked** by firmware (SError, panic). Only CMU_TOP reads are proven [A]. Hence step 1, one file at a time.
4. **Request semantics:** the firmware may treat ours as one floor among several (hardware then reads higher: logged, not
   fatal) or ignore it (stays 3172: no gain).
5. **DP underflow** at low MIF, more so without BTS programming (artifact 54). Test with DP unplugged first.
6. Reset or panic while lowered: the bootloader is expected to reinitialise DRAM on a warm reset [A]; if boot fails, hold
   Vol Down + Power. Stock floors MIF at only 1014000 on reboot (`freq_info[5]`); our 1352000 floor is above that.
7. The register decode assumes the vendor PLL formula and mux order; a wrong decode shows as "not enabling".
8. The gain may be small. Heat may come from elsewhere (panel path, power domains; artifact 59 section 4).

## 6. Read-only probe
| Address | Register | Decode |
|---|---|---|
| `0x1a3302cc` | CMU_TOP `PLL_CON3_PLL_SHARED_MIF` (sanity: readable today) | enable b31, stable b29, M [25:16], P [13:8], S [2:0] |
| `0x1c000600` | CMU_MIF mux `CLKMUX_MIF_DDRPHY2X` | [5:4]: 0 osc, 1 switch clock, 2 main PLL, 3 sub PLL |
| `0x1c00010c` | `PLL_CON3_PLL_MIF_MAIN` | MIF kHz = 26000 * M / (P << S) |
| `0x1c00014c` | `PLL_CON3_PLL_MIF_SUB` | same |

Only the MIF PLL named by the mux counts. Sources: `cmucal-sfr.c` l.12, 94, 96, 369, 3776-3786, 4441; `cmucal-node.c` mux parents l.1428.
The vendor file lists a single CMU_MIF block (`0x1c000000`), although the MIF has several memory channels [V]; whether
the others follow it was not checked.

## 7. On-phone test plan (lead)
Stop at the first unexpected result. Keep `ssh`/serial and `dmesg -w` open. Never dump whole regmap files.

1. **Read-only.** Fan on, DP unplugged. Watchdog armed: `wdctl` (if systemd is not using it:
   `modprobe s3c2410_wdt; (exec 3>/dev/watchdog0; while sleep 5; do echo -n . >&3; done) &`). `sync`.
   `insmod p3s_clkpeek.ko; D=/sys/kernel/debug/p3s_clkpeek`
   1. `cat $D/top_shared_mif_pll` (expect enable 1, stable 1).
   2. `sync; cat $D/mif_mux` (expect select 2 or 3). **Stop if it panics or errors.**
   3. `sync; cat $D/mif_pll_main`, then `..._sub`. Expected on the selected one: `M 366 P 3 S 0`, `3172000 kHz`.
   4. `cat $D/acpm_mif; cat $D/acpm_int` (expected 3172000000 and 800000000; `FREQ_GET` may be stale; 0 = not answered).

   If the selected PLL is **not** 3172000, stop: the hypothesis or the decode is wrong. Record the value and temperatures over several minutes;
   if it is already low, there is nothing to gain.
2. **Baseline temperature**, fan setting fixed, 10 minutes, artifact 31's loop.
3. **Load, disabled:** `insmod exynos2100-acpm-mif.ko; P=/sys/module/exynos2100_acpm_mif/parameters; F=$(echo /sys/class/devfreq/*acpm-mif*)`.
   Expect `loaded, disabled`, no `requesting` line, `cat $P/hw_khz` = 3172000.
4. **Same-rate request:** `modprobe exynos2100_acpm_cpufreq; sync; echo 1 > $P/enable`. Expect `requesting 3172000 kHz (previous request 0)`, `hardware reads
   3172000 kHz`, no `Timeout!`. Stop on any ACPM error.
5. **One step down:** first cap the CPUs so the floor does not apply:
   `for p in 4 7; do echo 2000000 > /sys/devices/system/cpu/cpufreq/policy$p/scaling_max_freq; done`
   (it must be loaded before step 4, or `enable` is refused: `modprobe exynos2100_acpm_cpufreq`). `sync; echo 2730000 > $P/target_khz`. Expect request and readback
   2730000, `$F/cur_freq` 2730000000. Stop if: readback differs (driver latches, reboot), any `Timeout!`, UFS/USB errors, or a hang.
6. Wait 5 minutes idle, then `dd if=/dev/urandom of=/dev/shm/t bs=1M count=512; sha256sum /dev/shm/t` twice (equal sums),
   `dmesg` clean. Then `echo 3172000 > $P/target_khz` and check the readback.
7. **CPU floor:** restore `scaling_max_freq` to 2080000, set `target_khz` 2028000, run `taskset 80 timeout 5 sh -c 'while :; do :; done'`.
   Expect 2288000 while busy and 2028000 about 0.5 s after. Then `echo 0 > $P/enable` (readback 3172000).
8. Only after all of that, in another session: one level at a time, 2535 -> 2288 -> 2028 -> 1716 -> 1352, ten minutes and a
   temperature log each. Stop when the temperature gain flattens.
9. With DP attached: repeat from 3172 downwards; watch for underflow or flicker; stay >= 2028000 for 4K60.
10. `rmmod exynos2100_acpm_mif` (expect a 3172000 request if it was lowered). Leave nothing autoloading: keep both
    `.ko` files outside `/usr/lib/modules`.
