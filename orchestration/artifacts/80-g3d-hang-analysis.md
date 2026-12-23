# 80. Why the G3D 221 MHz ACPM request hung the firmware

2026-12-23. Source analysis only. The phone was not contacted and nothing was built.
Marks: **V** verified in source or log, **I** inferred, **A** assumed.

- `S/` = `src/wt-merged7`
- `V/` = github.com/exy2100/android_kernel_samsung_universal2100 at `34237952ad8c476c274856c997f7c6e4e92a9946`
- `F/` = github.com/FlopKernel-Series/flop_exynos2100_kernel at `dc17ad08a8b4f7fcabd3f949d9c83ff11c5f80ee` (modified tree)

## 1. Most likely cause (I, strong; not yet read on the phone)

Linux had switched off `GATE_CLKCMU_G3D_SWITCH` (CMU_TOP `0x1a332074`), the input of the G3D switch divider. The firmware wrote
the divider to /3 and waited for the busy bit, which cannot clear without an input clock.

| # | Link | Evidence | Mark |
|---|---|---|---|
| 1 | Chain is mux `0x1108` -> gate `0x2074` -> divider `0x1868` (ratio [2:0], busy bit 16) -> shader mux `0x1044` | `V/.../cal-if/exynos2100/cmucal-node.c:1963,2444`; `cmucal-sfr.c:473,950,4662-4663`; `S/drivers/clk/samsung/clk-exynos2100.c:325-327,401-403,449-450` | V |
| 2 | Gate bits: 21 CG_VAL, 20 MANUAL, 28 auto gating | `V/.../cmucal-sfr.c:6066-6068` | V |
| 3 | Our kernel forces this gate to manual mode at boot, so only bit 21 controls it | `0x2074` is in `top_clk_regs` (`clk-exynos2100.c:183`), `top_cmu_info` has no `auto_clock_gate`; `S/drivers/clk/samsung/clk-exynos-arm64.c:42-43,120-129` | V |
| 4 | Panfrost keeps its clock prepared, and its OPP changes reparent `mout_cmu_g3d_shader` | `S/drivers/gpu/drm/panfrost/panfrost_device.c:43-53`, `panfrost_devfreq.c:43`, `panfrost_drv.c:1284-1289` (no clock-disable PM feature); shader chain `clk-exynos2100.c:1182-1210,1270-1281` | V |
| 5 | On reparent back to the PLL, CCF disables the old parent chain, including the gate (clears bit 21) | `S/drivers/clk/clk.c:2196-2200,2217-2220,2483-2497`; plain gate ops, `S/drivers/clk/samsung/clk.c:350-359` | V |
| 6 | The GPU idles at 82.875 MHz (switch path); step 1 of the ladder then pinned 130 MHz (PLL path) | artifact 70 section 5 (residency seen in an earlier session); artifact 76 section 9 (pin) | I for this boot |
| 7 | `switch_div` read `0x7` (= 663/8 = 82.875) before the request: Linux had used the switch path (the bootloader could also leave 7) | artifact 76 section 9 | I |
| 8 | After the request: `0x00010002` = /3 written, busy stuck; shader mux still 0; PLL still 130 | artifact 76 section 9 | V |
| 9 | A busy bit stays set while the divider input is gated, and the firmware polls it with no usable timeout | the vendor kernel expects busy to clear within 100 us of a write (`V/.../cal-if/ra.c:20-39,209-235`) | I / A |

**`clk_disable_unused` is not the mechanism.** The gate has `CLK_IGNORE_UNUSED` (`clk-exynos2100.c:403`), which only stops the late-init
sweep. It does not stop the refcounted disable of link 5. `clk: Disabling unused clocks` (dmesg 0.607 s) is therefore not the cause.
Nothing else holds the gate: the DT consumes `CLK_MOUT_CMU_G3D_SHADER` only (`exynos2100.dtsi` `cmu_g3d`), no consumer of id 62 or 63 (V by grep
of the 2100 DTS and Panfrost).

A second route gives the same state: if the bootloader left bit 21 = 0 with auto gating on, link 3 removes the auto gating (I).

## 2. What the vendor does

| Question | Finding | Mark |
|---|---|---|
| Is id 11 done by firmware? | Yes. An ACPM vclk only sends `FREQ_REQ`; the kernel writes no CMU register or regulator (`V/.../cal-if/cal-if.c:68-85`; artifact 76 section 1). On our request the firmware wrote `0x1868` itself, so it handles id 11 on channel 0 | V |
| `SET_INIT_FREQ` for G3D? | Not sent. Its only caller is devfreq (`F/drivers/devfreq/exynos/exynos-devfreq.c:675`); the Mali code has no call to it. The GPU is not a devfreq domain in the vendor DT (`devfreq_GPU` in the DM table is `available = "false"`, artifact 70 section 2) | V (F/) |
| Margins at boot? | `MARGIN_REQ` only if a `margin_g3d` or `volt_offset_percent` parameter is non-zero (`V/.../cal-if/fvmap.c:517-526`); defaults 0. Stock cmdline not checked | V / A |
| acpm-dvfs probe | Registers only the MIF notify channel (`V/.../cal-if/acpm_dvfs.c:272-300`); nothing for G3D | V |
| Does the vendor manage the switch gate? | No. `GATE_CLKCMU_G3D_SWITCH` appears only in node and SFR tables, in no vclk list. The divider and mux (not the gate) are in `cmucal_vclk_vdd_int_cmu` (`V/.../cmucal-vclk.c:31,83-84`) | V |
| Why the vendor works | It has no CCF that reparents and gates this path, so the gate keeps the boot state (automatic or on) | I |
| Guard before a request | No request while the GPU is powered off (`V/drivers/gpu/arm/exynos/frontend/gpex_clock.c:365-378`); the module already does this | V |

MIF works with the same interface: mainline registers no MIF switch gate (no `MIF_SWITCH` in `clk-exynos2100.c`), so CCF cannot gate
that path (V for the absence, I for the explanation). Note: artifact 62 says the MIF module was never run; it should be updated if it since was.

## 3. Alternatives, ranked

1. **Switch gate off** (section 1).
2. **A later step also fails.** Shader mux move, PLL relock, move back and the PMIC step were never reached or never observed. Fixing the gate may expose one (A).
3. **Voltage step.** The stuck bit does not show where the firmware stopped: with a gated input it sticks whether or not the firmware waits on it, so the saved state also fits a stop at the PMIC step. Against: on a raise voltage should precede clock (I), and the firmware served two BUCK1 reads just before the request (dmesg lines 963, 966, V; this shows the PMIC path works, not the write). Whether BUCK1 moved is unknown, the later read timed out.
4. **Another input in the chain** (switch mux `0x1108` or its source). Unlikely: Panfrost ran 82.875 MHz from it (I).
5. **Missing `SET_INIT_FREQ`, channel 0 instead of 5, id not handled.** Unlikely: the firmware computed and wrote the right /3 for 221 MHz (I).

## 4. What Linux must do

1. Hold `CLK_GOUT_CMU_G3D_SWITCH` (cmu_top id 62) prepared and enabled from before the first request until reboot.
2. Keep the existing rules: Panfrost pinned at 130, GPU runtime active.
3. Permanent fix: `CLK_IS_CRITICAL` on the gate (`clk-exynos2100.c:401-403`), or the future GPU clock provider holding it.

These are necessary by section 1; that they are sufficient is **not** proven.

## 5. Next experiment

**No firmware request can be guaranteed hang-free.** Do steps A and B first; they send no frequency request.
Watchdog armed, fan on, DP unplugged, `sync` before each step, fresh boot, GPU opted in (`p3s-gpu-init --target 4`).
`build/v103/.config` has `DEVMEM=y`, `STRICT_DEVMEM=y`, `IO_STRICT_DEVMEM` unset, so MMIO access should work if merged7 matches (I); a `devmem`
tool on the phone is assumed (A). Otherwise add these addresses to a read-only module like `diag/p3s_clkpeek`.

### A. Read-only (settles the hypothesis)

| Address | Register |
|---|---|
| `0x1a332074` | switch gate: bit 21 CG_VAL, bit 20 MANUAL, bit 28 auto |
| `0x1a331868` | switch divider: [2:0] ratio-1, bit 16 busy |
| `0x1a331108` | switch mux: [2:0] select, bit 16 busy |
| `0x1a331044` | shader mux: bit 0 (0 = PLL), bit 16 busy |
| `0x1a330100` | PLL_CON0 G3D: bit 4 (1 = PLL) |
| `0x1a33010c` | PLL_CON3 G3D: rate |

**First read, zero risk, no `devmem` needed:** `cat /sys/kernel/debug/clk/gout_cmu_g3d_switch/clk_{enable,prepare}_count` (not `clk_summary`).

Read twice:
- idle with `max_freq = 82875000`: expect bit 21 = 1, enable count 1, shader mux bit 0 = 1;
- with `min_freq = max_freq = 130000000`: expect **bit 21 = 0, enable count 0**, shader mux bit 0 = 0.

If bit 21 is 1 in the second read (or bit 20 is 0 with bit 28 set), the hypothesis is wrong: stop and do not send a request.

### B. Reproduce the stuck bit without firmware

Only in the second state above (pinned 130, `0x1044` bit 0 = 0, gate off). The divider output is then unused.
Let `g` be the value read at `0x2074`, `d` the value at `0x1868`.

1. `devmem 0x1a331868 32 0x2`, read back: predicted `0x00010002`.
2. `devmem 0x1a332074 32 $((g | 0x200000))`, read `0x1868`: predicted `0x00000002`.
3. Restore: `devmem 0x1a331868 32 $((d & 7))`, read busy = 0, then `devmem 0x1a332074 32 g`.

Low risk, not zero (these are live CMU writes, I). If bit 16 does not stick in 1, the mechanism of link 9 is wrong.

### C. One request, gate held (only if A and B match; can still hang)

Module changes in `drivers-oot/g3d-acpm/exynos2100-acpm-g3d.c`:
- in probe: `of_clk_get_from_provider()` on the `samsung,exynos2100-cmu-top` node, argument 62, then `clk_prepare_enable()`; the symbol is exported
  (`S/drivers/clk/clk.c:5381`). Do not release it while a request has failed or a rate is raised; simplest is never (reboot).
- refuse to send unless `0x2074` bit 21 = 1 and `0x1868` bit 16 = 0.

**After any timeout**, read `0x1a331868`, `0x1a331044`, `0x1a330100` and `0x1a33010c` by direct MMIO. Do not use `get`: it sends `FREQ_GET` to dead firmware.
If busy is 0 and the shader mux is still 0, the gate was not the stop point; suspect the voltage step.

Then the artifact 76 ladder: steps 1-3, one `set_khz 221000`, record `get` and BUCK1, `set_khz 130000`. No load unless BUCK1 rose. A hang costs a
reboot, which recovered cleanly last time (artifact 76 section 9).

**Reboot after the session, and keep `min_freq = 130000000` until then.** The firmware changes the divider behind CCF, which still believes /8. Unpinning could run
"82.875 MHz" at 221 MHz on the boot voltage (I).
