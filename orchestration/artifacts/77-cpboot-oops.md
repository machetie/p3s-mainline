# 77. `exynos_cpboot` probe oops on merged7a

2026-12-23. Phone not contacted. Labels: **[V]** verified here, **[I]** inferred, **[A]** assumed.
Line numbers are in `src/wt-cpbootfix`.

## Root cause
The reserved-memory entry for `linux,cma` keeps a `name` pointer into the built-in DTB in init memory.
It is not a cpboot bug.

1. `setup_machine_fdt` scans the built-in DTB in place (`arch/arm64/kernel/setup.c:195`). [V]
2. The early scan records only the dynamically placed regions, here `linux,cma`, with `rmem->name = uname`,
   a pointer into that blob (`drivers/of/of_reserved_mem.c:668`). [V code; V log: CMA is initialised first]
3. `unflatten_and_copy_device_tree` then copies the blob (`setup.c:371`, `drivers/of/fdt.c:1325`). The late scan
   adds the static regions with names from the copy, but never touches the CMA name. [V]
4. `free_initmem` frees and unmaps init (`arch/arm64/mm/init.c:389`). [V]
5. `of_reserved_mem_lookup` `strcmp`s entries in base-address order (`of_reserved_mem.c:879-882`), so any lookup
   of a region that sorts after CMA (0xac000000) faults. cpboot's `cp_rmem` is at 0x880000000. [V]

### Evidence that the faulting pointer is that name
- Load address: `pgdp=0x811a6000` (log line 557) minus `swapper_pg_dir`'s offset 0x106e000 gives `_text` at PA
  0x80138000; the log's line 6 reports `Kernel image misaligned at boot`. arm64 keeps `PA % 2 MB` in the kernel VA (`arch/arm64/kernel/pi/map_kernel.c:248`), so runtime
  addresses are `System.map` + 0x138000. [V]
- Fault `ffff800081345d04` - 0x138000 = `ffff80008120dd04` = `__dtb_start` (`ffff800081204d40`) + 0x8fc4. [V]
- Offset 0x8fc4 of the DTB inside `boot-v103-merged7a-hs.img` is the string `linux,cma`. [V]
- Registers: `(x21 - x19) / 0x28` = 17 entries left; with the 23 regions in the log the faulting index is 6,
  which is `linux,cma` after the sort. [I]

`drivers/of/of_reserved_mem.c` and `fdt.c` are identical to `src/mainline-v7.3`; the built-in DTB path in
`setup.c` that exposes the bug is a local (base tree) change. [V] Other architectures that call
`unflatten_and_copy_device_tree` with dynamic regions would be exposed too. [I, not checked]

## Fix (branch `cpboot-fix` from `689dd2807`, worktree `src/wt-cpbootfix`)
Patches in `patches/modem-fix/`.

| Patch | What | Needs |
|---|---|---|
| 0001 `of: reserved_mem` | **The real fix.** The late scan repoints dynamic regions' names at the surviving blob | **A new kernel `Image`** (built-in code). Not built or packed here; object compiles clean with `W=1` |
| 0002 `exynos-cpboot` | Interim: resolve `memory-region` with `of_parse_phandle` + `of_address_to_resource`, so no name lookup. Harness stubs updated | Module only; loads on the running 7a |

0002 is harmless to keep after 0001, or can be dropped then. It does not fix other late lookups on the 7a kernel.

## Module
`out/extmods-cpbootfix/exynos-cpboot.ko`
sha256 `ab6a09d34791bc748f7c7ed1dd7785407e2fc9eb4b01c6e0701919e449d43561`

- vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` and `this_module` 0x480, both equal to the 7a
  build's module. [V]
- Built on <build-host> with `M=build/ext-cpbootfix` against `build/v103-merged7a-hs` (`.config` and `Module.symvers`
  unchanged), `W=1`, no warnings. Built out of tree, so loading it sets the `O` taint flag. [V build, I taint]
- `test-cpboot.sh`: 18 passed with `CONFIG_EXYNOS_CPBOOT=y` added in a temporary copy (same caveat as artifact 66).
  `checkpatch --strict`: missing Signed-off-by and commit message form only (run on the first version of the patches).

- `nm -u` on the `.ko` shows `of_device_is_available` and `of_address_to_resource`, no `of_reserved_mem_*`. [V]
- Never loaded.

## Using it (not done)
On the running system, **before rebooting**: replace the installed `exynos-cpboot.ko` under
`/usr/lib/modules/7.3.0-p3s-rescue+/` and run `depmod -a` (or blacklist `exynos-cpboot` and `insmod` the new one by
path). Then reboot, because the oopsed module is stuck half-loaded. Rebooting first lets udev autoload the old
module again. [I]

## Rest of the probe path
The oops is in `cpboot_init_rmem`, so everything probe does before it has already run on the phone without a fault. [V log]
The `misc_register` calls, the optional ECT lookup and sysfs group creation have never run. Nothing found by reading
that would fault. What first load touches:
- pinctrl `default` state is applied: writes the `tray_detect` (gpa1-5) pin config. `GPIOD_ASIS`. [V code]
- `devm_regulator_get("vddrf")`: no enable in probe. The rail is handled by the regulator driver. [V probe]
- ioremap of `0x14020000` and the CP mailbox: mapping only, no access. [V]
- Three IRQs requested with `IRQF_NO_AUTOEN`: GIC configuration only. [V]
- Registers `/dev/cp_rmem0`, `/dev/cp_rmem1` (0600); `ect_mem` is optional. [V]
**Hazards after probe (only on access):**
- `cat .../cp_mbox` (CAP_SYS_ADMIN) reads mailbox registers and ioremaps CP shared DRAM with the CP off. Either
  could raise an SError if clock-gated or protected. Do not read it casually. [A]
- `mmap`/read of `/dev/cp_rmem*` touches CP-reserved DRAM, possibly firmware-protected. [A]
- Writing `cp_power`, `cp_smc_auth` or `sbd_enable` drives hardware.
- `p3s-modem.service`, if installed and enabled, starts once `cp_power` exists. [V unit file; not checked on phone]

## Same bug elsewhere on the 7a kernel
Any reserved-memory lookup after init is freed oopses until 0001 is in the Image, for example a `simpledrm`
rebind (`drivers/gpu/drm/sysfb/simpledrm.c:179`) or a module calling `of_reserved_mem_device_init`. [I] No `of_reserved_mem_` use found in `dp/*/*.c` or `drivers-oot/`. [V grep]

## Left over
- <build-host>: branch `cpboot-fix` and worktree `s21Ultra/src/wt-cpbootfix` (same patches, different commit hashes),
  `build/ext-cpbootfix`, `build/cpbootfix-chk`, `out/extmods-cpbootfix`. The usual rsync from the laptop would
  overwrite the worktree pointer; run `git worktree repair` there.
- <build-host> `/tmp/0001-DIAG-p3s-bt-115200.patch` belongs to another job. My first `git am` glob picked it up in my own
  new worktree and failed on committer identity; I aborted it there. The file is left in place.
