# Plan: merged7 integration build (two images)

Goal: one kernel line that carries everything built since merged6, split into a low-risk image (`merged7a`) and
one that adds the only node whose probe touches an untested peripheral (`merged7b`). Build and pack only. Do NOT
contact, flash or boot the phone.

Paths are under `/home/<user>/Documents/s21Ultra/`. Build host: <build-host> container (see `plans/build-host.md`),
build with `build-merged.sh -hs exynos2100-p3s-hs` as `build/v103-merged7m-hs/` does.

## Base
Branch `merged7-modem` (`315de71f5`), worktree `src/wt-merged7-modem`, also on <build-host>. Create branch `merged7`
from it in a new worktree `src/wt-merged7` (laptop and <build-host>). Leave `wt-merged6` and `wt-merged7-modem` alone.

## Steps (one commit each; after each: `git apply --check` first, then build the two DTBs with `W=1`)
1. Thermal tiers: `patches/thermal-policy/0001-*.patch`. It was only checked against merged5; if it does not
   apply, port by hand keeping the rule in its README (never more permissive than today).
2. Bluetooth firmware built in: `patches/bluetooth/0003-firmware-builtin.config` (config fragment; the firmware
   file is `BCM.samsung,p3s.hcd`, find the copy the Bluetooth report `orchestration/artifacts/64-bluetooth.md`
   names). Do NOT apply 0001/0002 (diagnostic).
3. Memory-clock driver in tree: `patches/mif-devfreq/0001-*.patch`, built as a MODULE (`=m`), never auto-loaded.
4. Haptics: `patches/haptics/0001-*.patch` (DT) and add `drivers-oot/cs40l25/` to the external-module build
   (output `out/extmods-merged7a/cs40l25.ko`). Module only, not auto-loaded.
5. Suspend: `patches/suspend/0002`..`0006` (0001 is merged6's diff and is already in the base: skip it). Read
   `patches/suspend/README.md` first and follow its order. Skip any patch the README marks as not ready and say so.
6. Debug options for the idle-wakeup hunt, as a config fragment: `CONFIG_FTRACE`, `CONFIG_FUNCTION_TRACER`,
   `CONFIG_IRQSOFF_TRACER` off, `CONFIG_TRACEPOINTS`, `CONFIG_IPI` tracepoints (`ipi:*` events present),
   `CONFIG_TIMER_STATS`-equivalent (`timer:*` events), `CONFIG_PM_DEBUG`, `CONFIG_PM_ADVANCED_DEBUG`,
   `CONFIG_CPU_IDLE` stats in sysfs. Keep only options that exist in this tree; list the ones dropped.
7. Build -> `out/boot-v103-merged7a-hs.img`, `out/modules-v103-merged7a.tar.xz`, `out/extmods-merged7a/`
   (`p3s_dp.ko`, `p3s_dpkms.ko` from the LIVE `dp/` sources, which now include the audio hooks; `p3s_dpaudio.ko`;
   `cs40l25.ko`; mif modules).
8. On top, one more commit: `patches/dp-audio/0001-*.patch` (PDMA0 / PL330 node). Build ->
   `out/boot-v103-merged7b-hs.img`, modules tarball and `out/extmods-merged7b/`.

## Checks that prove it
- Each build: rc 0, no new warnings against the merged7m log; avbtool check as in merged7m.
- Decompile both `-hs` DTBs: thermal tiers present; haptics node `haptics@40` under the bus at `0x10550000`;
  `pdma0` present in 7b and ABSENT in 7a.
- `.config`: modem options as merged7m (`MODEM_CONFIG_OK`), firmware built in, mif `=m`.
- vermagic of every `.ko` equals the kernel's. `sha256sum` of everything appended to `out/SHA256SUMS`,
  `sha256sum -c` passes.
- State plainly whether `p3s_dp.ko`/`p3s_dpkms.ko` differ from merged6's and why.

## Report
`orchestration/artifacts/73-merged7.md`: outputs with hashes, commits, what was skipped, every new thing that
probes at boot without a module load (this is the boot-risk list), and an install/rollback runbook modelled on
artifact 61. Return at most 200 words. Budget about 60 tool calls; if you pass it, stop and report what is left.
