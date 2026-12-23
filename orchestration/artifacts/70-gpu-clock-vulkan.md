# 70. GPU clock range and Vulkan on p3s (Mali-G78 MP14)

Researched 2026-12-23, read-only. The phone was not touched and nothing was built.
Labels: **[V]** verified (file:line or link), **[I]** inferred, **[A]** assumed.

- `S/` = `src/wt-merged6` (`07f5db54a`).
- `V/` = https://github.com/exy2100/android_kernel_samsung_universal2100/blob/34237952ad8c476c274856c997f7c6e4e92a9946 (vendor tree).
- `SDT` = stock DTB, carved from `stock/HZC2-XSA/vendor_boot.img` at the FDT magic, decompiled with `dtc`; node `mali@18500000`.
- `M/` = https://gitlab.freedesktop.org/mesa/mesa/-/blob/mesa-26.3.2

## 0. Short answers
- **83-130 MHz is all our DT lists.** 130 MHz is PLL_G3D as the bootloader left it; the other three are integer dividers of a 663 MHz shared PLL.
- **A DT-only change is not safe, so `patches/gpu-opp/` was not written.** The kernel does not control the GPU rail voltage.
- **The vendor changes GPU frequency with one ACPM request, id 11.** Reusing our mechanism looks possible [I], untested.
- **Vulkan:** upstream PanVK (26.3.2 and main) refuses G78. Only out-of-tree work supports v9.
- **GLES 3.1 is Panfrost's ceiling here.** Our patch only adds a model entry.

## 1. Why the range is 83-130 MHz
| Fact | Evidence [V] |
|---|---|
| OPPs 82.875 / 94.714 / 110.5 / 130 MHz, all "800 mV". Comment: 130 from PLL_G3D, the rest are SHARED4 (663 MHz) /8, /7, /6 | `S/arch/arm64/boot/dts/exynos/exynos2100.dtsi:206-235` |
| GPU clocks are CMU_G3D gates; `#cooling-cells`, `operating-points-v2` | same, `:1473-1490` |
| `fout_g3d_pll` is a `pll_0822x` with **no rate table** (NULL), so Linux cannot retune it | `S/drivers/clk/samsung/clk-exynos2100.c:205-206` |
| Shader mux picks `mout_pll_g3d` or `dout_cmu_g3d_switch` (3-bit divider); mux has `CLK_SET_RATE_PARENT` | same, `:257-264, 325-327, 449-450` |
| CMU_G3D below that is 1:1 (stretcher and divider are fixed factors) | same, "Stretcher/CLKDIVSTEP" block |
| `vdd_g3d` is a `regulator-fixed` placeholder for S2MPS23 BUCK1, "left at bootloader/OTP voltage" | `S/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts:107-119, 668-671` |
| Our PMIC driver models LDOs only, no buck, no set_voltage | `S/drivers/regulator/s2mps2x-acpm-regulator.c:250-312` |
| Devfreq is generic: `simple_ondemand`, upthreshold 45, `dev_pm_opp_set_rate` | `S/drivers/gpu/drm/panfrost/panfrost_devfreq.c:31-48, 90-230` |

The rail is confirmed: the stock DT overlay (`stock/HZC2-XSA/dtbo.img`, same carve-and-`dtc` method) has `BUCK1 { regulator-name = "vdd_g3d"; }`, 450000-1300000 uV, always-on [V]. So the 800 mV is a label. **The real rail voltage has not been read.**

**Rejected DT-only option.** OPPs at 663/4 = 165.75, /3 = 221, /2 = 331.5 MHz are mechanically possible through the existing divider [I]. They would run at an unknown voltage, probably the one set for a 130 MHz boot [A]. A higher PLL rate table in the clock driver has the same problem.

## 2. How the vendor sets GPU frequency
| Step | Evidence [V] |
|---|---|
| DT: `g3d_cmu_cal_id = <0xb04000b>` (ACPM_DVFS_G3D, index 11), `ect-coeff-index = 3` | `SDT`; `V/arch/arm64/boot/dts/exynos/vendor/exynos2100-gpu.dtsi` |
| `gpexbe_clock_set_rate()` is only `cal_dfs_set_rate(cal_id, clk)` | `V/drivers/gpu/arm/exynos/backend/gpexbe_clock.c` |
| Levels and voltages come from `cal_dfs_get_rate_asv_table()` (ECT, per chip ASV group) | same file; `V/drivers/gpu/arm/exynos/frontend/gpex_clock.c:79-115` |
| ACPM message `{id, kHz, FREQ_REQ=0, 0}` | `V/drivers/soc/samsung/cal-if/acpm_dvfs.c` `exynos_acpm_set_rate` |
| No clock request while the GPU is powered down (IFPO) | `gpex_clock.c:227-240` |
| No `dvfs_g3d` string in the Exynos 2100 `cmucal-vclk*.c`; the domain is the ACPM id | grep, 0 hits |
| Ids: MIF 0, INT 1, CPUCL0-2 2-4, ..., **G3D 11** | artifact 62 section 2 |

**Channel mismatch:** vendor `acpm_dvfs.c:325-330` requests the channel of its own node, which the stock DTB sets to **5** (`acpm_dvfs`, `acpm-ipc-channel = <0x05>`) [V]. Our CPU driver uses **channel 0** by default, and artifact 62 records that it works and that 5 never drains [V]. Whether G3D is accepted on channel 0 is untested.

**Voltage:** the ACPM firmware is expected to set BUCK1 itself with the frequency, as for the CPUs. I found no regulator set-voltage call in the files read (`gpexbe_clock.c`, `gpex_clock.c`), and no voltage backend in the driver's file list [I].

### Frequency table (stock DT; identical in the vendor dtsi)
| GPU MHz | down/up % | stay | MIF min MHz | CPU little min MHz | LLC ways | PLL_G3D M/P/S | Voltage |
|---|---|---|---|---|---|---|---|
| 858 | 78/100 | 5 | 3172 | 858 | 16 | 66/2/0 | ECT, not obtained |
| 767 | 78/93 | 5 | 2730 | 858 | 16 | 59/2/0 | " |
| 676 | 78/95 | 3 | 2535 | 858 | 16 | 52/2/0 | " |
| 585 | 78/95 | 1 | 2288 | 858 | 16 | 90/2/1 | " |
| 494 | 78/95 | 1 | 2028 | 858 | 16 | 76/2/1 | " |
| 403 | 78/95 | 1 | 2028 | 858 | 0 | 62/2/1 | " |
| 312 | 78/90 | 1 | 1539 | - | 0 | 48/2/1 | " |
| 221 (start clock) | 78/85 | 1 | 1014 | - | 0 | 68/2/2 | " |
| 130 | 0/85 | 1 | 676 | - | 0 | 80/2/3 | " |

- Table: `SDT` `gpu_dvfs_table` [V]. M/P/S: `V/drivers/soc/samsung/cal-if/exynos2100/cmucal-node.c:13-24` `pll_g3d_rate_table` (also lists 100 MHz) [V]. Rate = 26 MHz x M / (P x 2^S). There is no 455 MHz level.
- Other DT values [V]: `gpu_max_clock` 858000, `gpu_min_clock` 130000, `gpu_default_voltage` 850000, `gpu_voltage_offset_margin` 37500, throttle levels 858/767/676/585/494/403, runtime PM delay 50 ms.
- **Per-level voltages are not in the DT or vendor source read here.** No bootloader or ECT blob turned up in `firmware-stock/` or `downloads/` by filename search. Ticket T1 reads them.

### MIF constraint: PM QoS, not DM
- `devfreq_GPU` in the DVFS manager has `dm-index = <DM_GPU>; available = "false"; cal_id = <ACPM_DVFS_G3D>;` (`V/arch/arm64/boot/dts/exynos/vendor/exynos2100-dm.dtsi:79-84`) [V]. No DM constraint drives the GPU.
- The tie is the Mali driver's PM QoS: `clock_table[row].mem_freq` from column 5 above, raised **before** a clock increase and lowered **after** a decrease (`gpex_clock.c` `gpex_clock_set_helper`; `gpex_qos.c:236-257`) [V].
- Compute-workload table `gpu_cl_pmqos_table` (GPU: MIF min, little min) [V, `SDT`]: 858: 2028, 858 | 767: 1716, 858 | 676: 1539, 858 | 585: 1352, 858 | 494: 1352, 858 | 403: 1014, 858 | 312: 1014, - | 221: 676, - | 130: 546, -.
- The MIF column reads as a performance rule, not a hardware requirement [I].

## 3. Proposal: 130 / 221 / 312 / 403 MHz through ACPM
DT alone cannot do it. Stop at 403 for the first stage.

| Item | Detail |
|---|---|
| Clock provider | `clk-acpm.c` only knows gs101 (G3D = 5) and `acpm_exynos2100` has no `.acpm_clk_dev_name` (`S/drivers/firmware/samsung/exynos-acpm.c:927-936`) [V]. Add an Exynos 2100 table (ids 0..11, G3D 11), channel 0 as cpufreq uses |
| Stale cache | `FREQ_GET` keeps returning the boot value (artifact 62) [V]; the common clock framework would cache 130 MHz and may skip the request back to 130 [I]. The provider must remember the last set rate, as cpufreq does with `cur_khz` |
| Panfrost | For exynos2100, point the OPP core at a separate `dvfs` clock (`devm_pm_opp_set_clkname`) and use it for `clk_get_rate` in `panfrost_devfreq_init`; keep the three gates for enable [I] |
| Ownership | Remove the 82.875/94.7/110.5 OPPs. Set the shader mux to PLL_G3D (the 130 MHz state) once, then Linux never writes the G3D mux or divider again; firmware owns PLL and voltage. Two writers would fight |
| Power gating | Request 130 MHz before runtime suspend [I]; send nothing while gated (vendor behaviour [V]) |
| Order | Voltage before frequency is the firmware's job on this path [I]. Never add a Linux-side PLL change |
| DT | `clocks` += `<&acpm_ipc 11>` named `dvfs`; `#clock-cells` on the ACPM node; four OPPs. `opp-microvolt` stays 800000 only because the fixed regulator needs it; comment that firmware owns the voltage, or drop `mali-supply` handling for this SoC |
| MIF | No action while MIF stays at boot rate. With `exynos2100-acpm-mif` enabled (floor 1352, covers 221): need >= 1539 at 312 and >= 2028 at 403. First stage: forbid lowering `target_khz` below 2028000 when the 403 OPP exists |
| Cooling | Devfreq states become 0=403, 1=312, 2=221, 3=130. The existing map indices stay valid (`exynos2100-p3s.dts:869-904`) [V]: from 85 C the GPU is capped no lower than 221 MHz (states 0-2), from 95 C held at 221-130 MHz (states 2-3) [I]. `patches/thermal-policy` comments assume four low OPPs and must be rebased |
| Critical trip | `gpu-thermal` has passive 85/95 and `hot` 115, **no `critical`** [V, same lines]. Add one (110 C, artifact 13) before raising clocks, after checking sensor 3 reads sanely |

### Risks
1. Firmware changes frequency but not voltage for G3D (unproven) → GPU hangs, faults or corruption. T2 reads BUCK1 to rule this out.
2. Firmware may need `SET_INIT_FREQ` first, which the mainline handle cannot send [A] (CPU requests work without it).
3. Channel: the vendor uses 5, we would use 0 (section 2). Firmware may ignore G3D there.
4. A wrong or ignored request: `FREQ_GET` is stale, so only the CMU_TOP PLL readback proves the rate.
5. Heat: stock makes 70 C its first G3D passive trip; we start at 85 C (artifact 63).
6. Boot-time concurrency: `p3s-gpu-init` opt-in should stay, so a bad OPP cannot boot-loop the phone [I].

## 4. Vulkan
**Arch:** 0x9202 is arch 9 (Valhall, job manager): the measured ID and "GPU_ID arch 9" are in `S/p3s-rescue/mesa/mesa-25.0.7-panfrost-add-Mali-G78.patch` [V].

**Why upstream cannot:** its JM command files are built for Bifrost (6, 7) only. The fork had to add v9 to `jm_archs` plus `jm/panvk_vX_cmd_draw_valhall.c` and others, so the Valhall draw path on job manager is what upstream lacks [I].

| Question | Finding |
|---|---|
| Is v9 built? | No. `foreach arch : [6, 7, 10, 11, 12, 13, 14]`, `jm_archs = [6, 7]` (`M/src/panfrost/vulkan/meson.build:89,145`). Main is the same (`:146`) [V] |
| Does it load on G78? | No. `panvk_physical_device.c:453-477`: 6, 7, 11, 14 need `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER`; 10, 12, 13 load; default returns `VK_ERROR_INCOMPATIBLE_DRIVER` "not supported". Main identical (`:399-423`). The env variable does **not** help v9 [V] |
| Docs | `M/docs/drivers/panfrost.rst`: G57/G68 (v9) has GLES 3.1 and an empty Vulkan column; G71-G76 and v10+ are listed for Vulkan [V] |
| Model table | Main has 9.0.1, 9.0.3, 9.2.4, no 9.2.2 [V] |
| `-Dvulkan-drivers=panfrost` with our patch | Should build [I], but exposes no device on this phone [V from the switch] |
| Upstream v9 work | MR title searches ("panvk v9", "panvk JM") showed v9+ feature MRs and JM fixes, none adding a v9 job-manager backend. Not exhaustive. "panvk/v9+" in a title does not mean v9 is built |

**Out of tree:** https://github.com/t70-pro-multi-os/mesa (branch `t70pro`, last commit 2026-12-21) has `jm_archs = [6, 7, 9]`, v9 in the build list, and v9 behind the "broken driver" variable [V, read in its source]. Its description names a G57 tablet on panfrost; its model table has G57/G68 but no G78 [V]. Its quality is self-reported; no conformance. Expect to add the 9.2.2 entry [I]. Kbase-based forks claim G78 works (e.g. https://github.com/zenithblue-oss/panvk-kbase-android) but use Android's kernel driver, not Panfrost. A conformant-enough Vulkan on G78 should not be expected.

**Our Mesa patch** (artifact 22 section 3; the in-kernel-tree copy is for 25.0.7) [V]: one line in `pan_model.c`: `VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G78", "G78", MODEL_ANISO(ALL), MODEL_TB_SIZES(16384, 8192), MODEL_RATES_X(2, 4, 8, 32, 32, 8))`. Configured with `-Dgallium-drivers=panfrost -Dvulkan-drivers=`. Tile-buffer sizes are borrowed from a sibling model [I].

**GLES:** nothing is disabled by the patch [V]. Panfrost is not in the GLES 3.2 "all DONE" list and lacks `OES_geometry_shader` (`M/docs/features.txt:274-288`) [V]. So 3.1 is the upstream ceiling. The t70 fork carries geometry/tessellation emulation for v9 [V, commit titles].

## 5. Performance sanity
**Premise not checked:** I have no measurement of "fluid". The panel is 1440x3200 (simpledrm, artifact 22); 1080p applies to an external monitor.

Peak fill = 14 cores (`0xee0cee` has 14 bits) x 2 pixels/clock (`MODEL_RATES_X` first field; per core, `pan_model.h` `rates`) = 28 px/clock.

| MHz | Peak Gpix/s | Full 1440x3200 layers per frame at 120 Hz (peak) |
|---|---|---|
| 82.875 | 2.3 | 4.2 |
| 130 | 3.6 | 6.6 |
| 221 | 6.2 | 11 |
| 403 | 11.3 | 20 |

One full layer at 120 Hz = 0.55 Gpix/s. A compositor with wallpaper, windows and bars needs about 2-4 layers, 1.1-2.2 Gpix/s [A]. Real throughput is well below peak (memory bandwidth, blur, shaders) [A].

**Estimate for a 1440x3200@120 compositor:** need 1.1-2.2 Gpix/s. With a derate of 25-50 % of peak [A], usable fill is 7-14 Mpix/s per MHz, so about **80-320 MHz**; 221 MHz sits in the middle. At 25 % derate and 4 layers, 130 MHz is too slow (needs about 320).

The 2 pixels/clock figure comes from the third-party model patch; `pan_model.h` defines the field as per clock per shader core [V], the G78 value itself is not independently checked.

The observed 99 % residency at 82.875 MHz with upthreshold 45 means the current load is **not clock-bound** [I]. Higher OPPs are for heavy effects, 120 Hz and games, not a proven desktop need. 221 MHz is a sensible first target; go further only if devfreq sits at the top under a real load. Check: `cat /sys/class/devfreq/18500000.gpu/trans_stat` while using it.

## 6. Not checked
- Live rail voltage, ECT contents and ASV group; whether firmware accepts id 11; whether it needs `SET_INIT_FREQ`.
- Which mux/divider state firmware leaves after a G3D request.
- The running `/opt/mesa-g78` build itself (taken from notes and the task).
- Whether the t70 fork builds for glibc/Wayland.
- Bootloader/ECT: `stock/`, `firmware-stock/` and `backups/partitions-2026-12-23/` listings showed no bootloader image to parse ECT from.

## 7. Tickets

### T1: read-only baseline (kernel module, no requests that change state)
- Files: extend `diag/p3s_clkpeek/` (or new `diag/p3s_g3dpeek/`).
- Read: CMU_TOP `0x1a330100` (PLL_CON0_PLL_G3D), `0x1a33010c` (CON3: M [25:16], P [13:8], S [2:0]), `0x1a331044` (shader mux), `0x1a331868` (switch divider). S2MPS23 BUCK1 `B1M_OUT1`, PMIC reg `0x1E` over ACPM PMIC channel 2 (`V/include/linux/mfd/samsung/s2mps23-regulator.h:101`); non-EVT0: uV = 300000 + reg x 6250 (`V/drivers/regulator/s2mps23_regulator.c:437-452, 579`, group 1; check the EVT revision via PMIC id, EVT0 uses other registers). Copy the ECT region (`0x90000000`, size `0x3a000`, artifact 59) to debugfs.
- Check: builds `W=1` clean; on phone, PLL decodes to 130 MHz at the 130 OPP; BUCK1 value recorded.
- Phone test: GPU busy or `power/control=on`; watchdog armed; `sync`; one file at a time. **Stop** on SError, panic, ACPM timeout, or a PLL that does not decode to 130 MHz.
- Follow-up offline: parse ECT ASV for dvfs_g3d and fill the voltage column.

### T2: one ACPM request, by hand (depends on T1)
- Files: new out-of-tree module `exynos2100-acpm-g3dtest` modelled on `patches/mif-devfreq/`; off by default; no OPP or DT change.
- Before loading: pin devfreq (`performance` is not built in, so set `min_freq = max_freq = 130000000`), keep the GPU powered, no GPU workload.
- Steps: request 130000 kHz (same rate) → readback; request 221000 → read PLL and BUCK1; run `gbmprobe`/`kmscube` 5 min; request 130000 → readback.
- Channel: module parameter `chan`, default 0; try 5 only in a separate session if 0 is ignored (5 is reported not to drain).
- Watchdog armed, `sync` before each request.
- Pass: PLL decodes 221, mux ends on PLL_G3D, BUCK1 does not fall (expected to rise or already cover the 221 ECT voltage from T1), no faults.
- **Stop and reboot** on: any `Timeout!`, readback mismatch, BUCK1 below the ECT voltage for that level, `panfrost` fault or job timeout, gpu-thermal above 80 C.
- Then repeat for 312 and 403, one session each.

### T3: integration (depends on T2 passing)
- Files: `drivers/clk/samsung/clk-acpm.c`, `drivers/firmware/samsung/exynos-acpm.c`, `drivers/gpu/drm/panfrost/panfrost_devfreq.c` (+ `panfrost_device.c` for suspend), `arch/arm64/boot/dts/exynos/exynos2100.dtsi` (ACPM `#clock-cells`, GPU `clocks`, `gpu_opp_table`), `exynos2100-p3s.dts` (`gpu-thermal` critical 110 C and maps), rebase `patches/thermal-policy/`, config `CONFIG_EXYNOS_ACPM_CLK`.
- Check: build `Image dtbs modules` with no new warnings; `dtbs_check` on the two nodes.
- Phone test: watchdog armed, `sync` before each step; GPU still opt-in; `available_frequencies` shows 4; for each, set min=max and confirm by PLL readback and BUCK1; 100 suspend/resume cycles of the GPU (runtime PM); 30 min load with temperature log; verify cooling by watching `cur_state`. **Stop** on the T2 conditions or 95 C.

### T4 (optional): PanVK experiment, userspace only
- Build the t70 fork (pin a commit, review the diff against 26.3.x first; it is third-party code) with `-Dvulkan-drivers=panfrost` into `/opt/mesa-g78-vk`; add the 9.2.2 model entry. Build off the phone if possible (artifact 22 records overheating on on-device builds). Do not replace `/opt/mesa-g78`.
- Check: `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 vulkaninfo` names G78; `vkcube` 5 min; a `dEQP-VK.api.smoke*` run.
- **Stop** on GPU faults, hangs needing reboot, or above 90 C.
