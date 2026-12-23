# Plan: merged9 integration build (one image)

Goal: next kernel image on top of merged8a, which runs on the phone now (2026-12-23). Build and pack only. Do NOT
contact, flash or boot the phone. Paths under the project root. Build host and method: `plans/build-host.md`,
`orchestration/artifacts/78-merged8.md` (copy its method, scripts, checks and report layout).

Owner's priorities since merged8: Bluetooth, Wi-Fi, GPU acceleration, screen control, buttons. Modem/SIM, NFC and
S Pen are dropped.

## Base
Branch `merged8` at the merged8a commit (the one before the PDMA0/dp-audio commit; artifact 78 names both). New
branch `merged9` in a new worktree `src/wt-merged9` (laptop and build host). Modify no existing worktree and
nothing under `dp/` or `patches/` (ported copies go to `patches/merged9-ports/`).

## Steps (one commit each; DTBs with `W=1` after each DT change)
1. Remove the S Pen and NFC work: `git revert` the commits that came from `patches/spen/` and `patches/nfc/`
   (device-tree nodes, the `hsi2c_9` bus, `wacom_avdd`, config `NFC*`, `TOUCHSCREEN_WACOM_W9000`). Keep the hall
   (cover) switch. Keep the modem driver code but make sure nothing loads it at boot: set the modem node
   `status = "disabled"` in the p3s DTS (do not revert the reserved-memory core fix `patches/modem-fix/0001`).
2. Suspend resume fixes: `patches/suspend-fix/0001` (keep `pd_hsi0` on) and `0002` (UFS PM level).
   Background: `orchestration/artifacts/81-suspend-resume-fix.md`.
3. GPU frequency scaling through the firmware: `patches/g3d-dvfs/0001..0004` (branch `g3d-dvfs`, worktree
   `src/wt-g3d`, report `orchestration/artifacts/86-g3d-dvfs.md`), including `CONFIG_EXYNOS_ACPM_CLK=y`.
   Read section "Risks" of that report: the new DT link between the ACPM node and `cmu_top` must not be able to
   break PMIC/thermal/cpufreq probing. Check by reading the probe path that a failure to get the gate clock makes
   only the GPU clock fail (defer or error) and nothing else; if that is not so, fix it in a ported patch and
   say what you changed.
4. Build -> `out/boot-v103-merged9-hs.img`, `out/modules-v103-merged9.tar.xz`, `out/extmods-merged9/` with EVERY
   out-of-tree module rebuilt against this build: `p3s_dp` (live `dp/p3s_dp`), `p3s_dpkms` from the snapshot
   `dp/p3s_dpkms.before-slice7/` (that is the slice 6 state verified on the phone; another worker is editing the
   live `dp/p3s_dpkms/`), `p3s_dpaudio`, `drivers-oot/cs40l25`, the mif modules, `p3s_clkpeek`,
   `dp/p3s_panel_probe.panel-s3`. Do NOT build or ship `drivers-oot/g3d-acpm` (it must not be loaded on this
   kernel) or NFC/wacom modules.

## Checks that prove it
As artifact 78: build rc 0 with no new warnings, avbtool verify, vermagic and `.gnu.linkonce.this_module` size
equal across kernel modules and every external `.ko`; decompiled `-hs` DTB shows: no `wacom`/`nfc` nodes and no
`i2c@105e0000`-style S Pen bus, modem node disabled, hall key present, haptics node, CMA `size = <0xc000000>`,
`display@19f00000`, `pd_hsi0` always-on property, GPU OPP table with 130/221/312 MHz enabled and the GPU clock
pointing at the ACPM clock. `.config`: `EXYNOS_ACPM_CLK=y`, no `NFC`, no `TOUCHSCREEN_WACOM_W9000`.
`sha256sum` of all outputs appended to `out/SHA256SUMS`; `sha256sum -c` passes. State whether module layout
differs from merged8a.

## Report
`orchestration/artifacts/88-merged9.md`: outputs with hashes, commits, anything skipped, what is new at boot
without a module load, install/rollback runbook, and the first-boot checks (GPU: `cur_freq` moves between
130/221/312 MHz under load, BUCK1 follows, no ACPM `Timeout!`; idle current against merged8a because the GPU
report says runtime PM is forbidden by default; suspend dry runs per artifact 81). Return at most 200 words.
Budget about 60 tool calls; past it, stop and report what is left.
