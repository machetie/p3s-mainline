# 85. Upstream PR preparation

2026-12-23. Nothing pushed, forked or written to GitHub. Phone not contacted.

## Upstream state
- omnipha main: `c3f0fc2bf` (Merge #254). Our base `4e96a5b7b` is 9 commits behind.
- The clone in `src/omnipha-linux` was shallow; I ran `git fetch --unshallow` (and fetched `fix/suspend-148` into FETCH_HEAD).

## Conventions seen
- No project CONTRIBUTING; the docs are `Documentation/p3s/STATUS.md` and `status-details.md`.
- PR/commit title: `area: subject (#issue)`. One issue per PR; several commits are normal. Body: cause, changes, measured results with device and commit, host test counts, `Refs #N`.
- omnipha's own commits carry no `Signed-off-by`. Code PRs often add `p3s-rescue/scripts/test-*.sh` host tests (wired in `.github/workflows/host-tests.yml`) and docs updates; docs pins are checked by `test-docs-consistency.sh`.

## Candidates
| Candidate | Verdict | Reason and evidence |
|---|---|---|
| Haptics I2C bus (DT) | qualifies, bus nodes only, with a caveat | `dp/results/g3d-221-timeout-2026-12-23.dmesg:710,729,733`; `78-merged8.md:116`. Upstream `STATUS.md:41`, issue #232 (closed). The bus-only DTB was never booted. Felt pulses are not recorded in any project file. |
| Haptics `haptics@40` child | fork | No binding or driver on main; properties follow our out-of-tree driver. |
| Reserved-memory name use-after-free | fork | Real bug: `77-cpboot-oops.md`, `dp/results/merged7a-boot1-dmesg-2026-12-23.txt:546`. Not reachable on upstream p3s: no dynamic reserved region in its DTS (our `4a8ffe44b` adds `linux,cma`) and cpboot is built in. The fix has no isolated phone result. |
| cpboot `reg` workaround, cpboot driver | fork | The driver is omnipha's; the workaround only serves our old Image. |
| Type-C moisture latch reset | fork | `43-typec-water.md:5-10` proves the manual register write; nothing in the files shows the patch's automatic path firing. |
| CPU idle handshake / idle states | fork | No phone measurement found; `42-idle-pmu.md:3` says nothing was run. The 58 to 81 % figure is in no file searched. |
| Thermal tiers | fork | `63-thermal-policy.md:3`; load behaviour unmeasured. |
| CMA 64 to 192 MiB | fork | Only serves out-of-tree panel work. |
| Bluetooth | fork | `patches/bluetooth/` holds only diagnostics and a firmware config; no driver fix. |
| DSI-1 naming, charge clamp (`f53d67ebd`) | fork | No phone result in the files (`plans/panel-kms.md:207` is an expectation). Two topics in one commit. |
| Touch resume (`ac3087d79`) | fork for now | Ran in `pm_test=devices`: `suspend-pmtest-crash-2026-12-23.txt:938` returns 0; touch afterwards and which path ran are not recorded. Bug exists on main (`s6sy761_resume`). Strongest next candidate. |
| PSCI no SYSTEM_SUSPEND, PMU blockers | fork | No recorded phone check of the change; blockers depend on idle work. |
| Power-off with PMIC IRQ domain (`e8f2921c5`) | fork | Depends on omnipha's unmerged `fix/suspend-148`. |
| Charger commits, `75783831a`, `1cbf105a9`, unboundsrv patches | excluded | Not ours. |
| Hall, NFC, S Pen, DP audio DT, MIF, PD request, DP replug, DP retry | fork | No phone result found (`HARDWARE.md` lists hall, NFC, S Pen, DP audio as missing). DP parts rely on out-of-tree modules. Not examined as deeply as the rows above. |

## Prepared branch
- `pr/p3s-haptics-i2c` in `src/wt-pr`, commit `4a71df257`
- 2 files, 45 insertions (`exynos2100.dtsi` 36, `exynos2100-p3s.dts` 9); no binaries
- author and committer: the configured global identity (GitHub noreply address)
- DTB: `make ARCH=arm64 LLVM=1 W=1 exynos/exynos2100-p3s.dtb` on the laptop, passes; remaining warnings are on other nodes (baseline not built separately)
- added `exynos2100.dtsi` lines: identical to the phone-tested `aa765de96`
- host tests: the `test-*.sh` scripts that read the two DTS files or mention haptics or hsi2c, plus `test-ci-coverage.sh`, all pass (`test-haptic-audit.sh` 9/0); `test-docs-consistency.sh` with CI arguments is 79 passed, 2 failed, the same on untouched `origin/main` (stale SHA pins)
- checkpatch `--strict`: 0 errors, 2 warnings (both the Co-Authored-By trailer)
- PR text: `patches/upstream-pr/p3s-haptics-i2c.md`

## Open questions for the owner
1. Send the bus alone, or first boot it on the phone without the child node (read the chip ID with `i2ctransfer`)? "Verified only" argues for booting first.
2. Trailer: the task asked for "Claude Fable 5.2"; I used the worker's own attribution line, "Claude Sonnet 5.6". Keep or drop?
3. Reserved-memory fix: offer as hardening (upstream or mainline)? To verify it: boot with the fix and the old cpboot module.
4. Please record in the project files any results that exist only in conversation (idle 58 to 81 %, brightness slider, felt haptic pulses, post-resume touch); candidates can then be re-judged.
5. Found on the way, not fixed: `exynos5-hsi2c` times out on a 5400-byte write at 400 kHz (likely its fixed timeout; inferred). Possible separate fix.
