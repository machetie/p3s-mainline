# Tighten monitor detection in p3s_dp / p3s_dpkms

## Goal
`p3s_dp_sink_state()` (dp/p3s_dp/p3s_dp.c) currently reports a monitor when the
Type-C port is in host role with `ccstat == 2` (patched in on 2026-12-22 as a
workaround for a power-role flip on replug). A USB hub or stick also puts the
port in host role, so it can be mistaken for a monitor. Make "connected" mean
"a DisplayPort sink really answers".

## Constraints
- Module-only change if at all possible (dp/p3s_dp, dp/p3s_dpkms). Do not change
  the kernel tree unless there is no other way; if you must, stop and report.
- Nothing may be run on the phone. Build only (<build-host>: `ssh <user>@<build-host>`,
  `/home/<user>/s21Ultra`, kernel build dir `build/v103-merged1-hs`, see
  orchestration/artifacts/35-dpkms-decon2.md and 36-merged-kernel.md for how the
  modules were built for the running kernel `7.3.0-p3s-rescue+`).
- Never dump a whole regmap `registers` file; no new debugfs that does.
- Keep the replug workaround working: after a power-role flip the phone is
  source (`ccstat 2`) and DP alt mode is still valid.

## Steps
1. Read `p3s_dp_sink_state`, the AUX/DPCD helpers and how drv.c /
   backend_decon2.c call it (detect, hotplug poll).
2. Find what the Type-C driver (src/wt-merged, drivers for max77705-typec)
   exposes about alt mode: the debugfs `status` prints `altmode N` and dmesg
   prints "DisplayPort mode entered (… pin C)". Prefer an existing exported
   symbol or a typec altmode sysfs/partner state readable from the module; do
   not parse dmesg.
3. New rule: connected only if (a) DP alt mode is entered (or, if that state is
   not reachable from a module, the pin assignment / HPD state the module can
   already read), AND (b) an AUX read of DPCD 0x000 (DPCD_REV) succeeds with a
   sane value (0x10..0x14). Cache the result so the hotplug poll does not issue
   AUX traffic more than once per poll, and never during an active scanout
   unless the existing code already does.
4. Disconnect: AUX failure N times in a row (pick 2 or 3) or alt mode left.
5. Build both modules without warnings against the merged1 kernel; put them in
   `out/extmods-detect/` with sha256 sums.
6. Write `orchestration/artifacts/38-dp-detect.md`: what changed, what is
   assumed and not proven, and an exact on-phone test list for the lead
   (monitor, USB stick, hub without monitor, replug with role flip).

## Proof
- Build log clean; `modinfo` vermagic matches `7.3.0-p3s-rescue+`.
- A short reasoning table in the artifact: each of the four cases above and
  which condition decides it.

Budget: about 60 tool calls. If you pass it, stop and report what is left.
Return at most 200 words.
