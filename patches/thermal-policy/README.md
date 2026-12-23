# thermal-policy: tiered passive cooling for p3s

`0001-arm64-dts-exynos2100-tiered-passive-cooling.patch` is a plain `git diff` against `typec-water`
`07f5db54a` (the merged5 kernel source). It also sits uncommitted on the build host: branch `thermal-policy`,
worktree `/home/<user>/s21Ultra/src/wt-thermal`. No config change is needed. Not booted.

merged5 **already had** 70 C passive trips with full-range CPU cooling maps. This patch is a retune:

| Trip (C, hysteresis 5) | prime cpu7 (states of 0-16) | mid cpu4-6 (0-16) | little cpu0-3 (0-18) | GPU (0-3) |
|---|---|---|---|---|
| 70 passive | 0-max, one state per step | 0-max | 0-max | 0-1 (110.5 MHz) |
| 80 passive | at once to state 5 (1600 MHz) or lower | same (1600) | state 4 (1800) or lower | 1-2 (94.7) |
| 90 passive | at once to state 10 (1100 MHz) or lower | same (1100) | state 9 (1300) or lower | 2-max (82.9) |

The CPU maps have no upper bound below `max`, so the policy is never weaker than merged5's single `0-max` map;
the 80 and 90 C tiers add floors.

Polling: passive 50 ms to 250 ms, idle 1000 ms to 2000 ms (GPU: 250 unchanged, 1000 to 2000).
Critical 110 C and the existing `hot` trips are unchanged.

States assume the default frequency tables of `exynos2100-acpm-cpufreq` (19/17/17 entries). If a table is
overridden by module parameter with fewer than 11 (little: 10) entries, the thermal core rejects the map.

Whether it applies to the merged6 tree was not checked.

Apply: `git apply` in a tree at `07f5db54a`, then build as usual. Undo: `git apply -R`.

Checks done: `make W=1` of both p3s DTBs, 4 warnings before and after, identical; `checkpatch.pl` clean;
decompiled DTB inspected. `dtbs_check` not run (no `dtschema` on the build host or laptop).
