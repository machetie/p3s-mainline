# Plan: merged8 integration build (two images)

Goal: the next kernel image on top of merged7a, which runs on the phone now (2026-12-23). Build and pack only.
Do NOT contact, flash or boot the phone. Paths are under `/home/<user>/Documents/s21Ultra/`. Build host and
method: `plans/build-host.md`, `orchestration/artifacts/73-merged7.md` (copy its method, checks and report layout).

## Base
Branch `merged7` at `689dd2807` (the 7a tip; NOT `67b3aa22f`, which adds the PDMA0 node). New branch `merged8` in
a new worktree `src/wt-merged8` (laptop and <build-host>). Modify no existing worktree, nothing under `dp/`, `patches/`
(put ported copies in `patches/merged8-ports/`).

## Steps (one commit each; `git apply --check`/`git am` first, DTBs with `W=1` after each DT change)
1. `patches/modem-fix/0001` (core fix: reserved-memory name freed after init) and `0002`. Background: artifact 77.
   The phone oopsed without 0001, so check in the built `vmlinux`/source that the fix is really in.
2. `patches/charger/0001..0003` (artifact 74). Do NOT add `constant-charge-current-max-microamp` to the DT.
3. `patches/hall/`, `patches/nfc/` (with its config fragment, modules only), `patches/spen/` (artifact 75).
   These were made on `67b3aa22f`; port if needed.
4. Haptics driver: build `drivers-oot/cs40l25/` as it is now on the laptop (it has a bus fix made today: own
   regmap bus with 2048-byte transfers). It is verified on the phone, so it may autoload: no blacklist for it.
5. Panel ticket K1 and slice 4 from `plans/panel-kms.md` (sections "Ticket K1" and "Slice 4"; where that text
   says merged6, read merged7a): CMA node 64 MiB -> 192 MiB, the `display@19f00000` node, `P3S_KMS_HELPERS`
   selecting `DRM_GEM_DMA_HELPER`. Run its build checks. NOTE for the node's interrupts: on the phone the frame
   interrupts are GIC hwirq 281 and 282 (SPI 249 and 250) and both fire at 60 Hz (verified today).
6. Build -> `out/boot-v103-merged8a-hs.img`, `out/modules-v103-merged8a.tar.xz`, `out/extmods-merged8a/` with
   EVERY out-of-tree module rebuilt against this build (module layout can change between builds; the loader then
   refuses old ones): `p3s_dp`, `p3s_dpkms`, `p3s_dpaudio` (live `dp/`), `cs40l25`, the mif modules,
   `drivers-oot/g3d-acpm`, `drivers-oot/spen` if present, the panel probe snapshot `dp/p3s_panel_probe.panel-s3`,
   and the NFC modules.
7. One more commit on top: `patches/merged7-ports/` dp-audio port (PDMA0 node), as merged7b did. Build ->
   `out/boot-v103-merged8b-hs.img`, modules tarball, `out/extmods-merged8b/`.

## Checks that prove it
As artifact 73: both builds rc 0 with no new warnings, avbtool verify, vermagic and `.gnu.linkonce.this_module`
size equal across kernel modules and every external `.ko`, decompiled DTBs show: CMA `size = <0xc000000>`,
`display@19f00000`, hall key, NFC node, S Pen node, haptics node; `pdma0` only in 8b. `sha256sum` of all outputs
appended to `out/SHA256SUMS`, `sha256sum -c` passes. State whether module layout differs from merged7a (can the
phone keep its merged7a modules or not).

## Report
`orchestration/artifacts/78-merged8.md`: outputs with hashes, commits, anything skipped, the list of things new
at boot without a module load, autoload traps (which modules udev would load and what they touch), and an
install/rollback runbook. Return at most 200 words. Budget about 60 tool calls; past it, stop and report what is
left.
