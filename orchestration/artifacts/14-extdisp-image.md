# 14. Flashable external-display boot image (GCC build on <build-host>) and test kit

No phone contact. **Nothing here has been booted.**

## Outputs (`out/`, appended to `out/SHA256SUMS`)
- `boot-v103-extdisp.img`: 67108864 bytes (kernel 20011520, ramdisk 4366554, unpadded 24387584 plus AVB footer).
- `modules-v103-extdisp.tar.xz`: `lib/modules/7.3.0-p3s-rescue+`, stripped, numeric owner 0, 17 modules.
- `Image` and `initramfs.cpio.gz` are not copied to `out/`; they stay in <build-host> `build/v103-extdisp-rescue/`.

sha256:
- `boot-v103-extdisp.img` `c25d860985f9fbb205dbf0a093b642090f831aac6f59a75202d9cdd2522421a9`
- `modules-v103-extdisp.tar.xz` `b65a8e30ebbf196170863bff24c0009e0cbbb61ff817073934804b98da327e4c`
- `Image` `c9fa075cbd97d0273541e9d63b9e45926578f34d428fbd802eb65e80acfdde5e`
- `initramfs.cpio.gz` (new) `df4b4e3cf4c8f0f41a96fa0f2ebb62aafcdbd15ef8bcc108af1d0e961ad7f111`

## Build
`build/v103-extdisp-rescue/build.sh` on <build-host> (log `build.log`): `MAKE_EXIT=0`, no `warning:` lines, GCC 14.2.0, `src/wt-extdisp` at `83fb31ede`.
`build.log` is from the second invocation (the first stopped because `depmod` was not on PATH), so it lacks the full pass-1 compile output; the first run's `warning:` grep showed none.
Pass 1 (`INITRAMFS_SOURCE=""`) builds the modules; the cpio is regenerated; pass 2 embeds it. `.ko` files unchanged by pass 2.
The built-in DTB is in the Image and identical to the laptop LLVM build's (`7de03ac3...`).

**The initramfs is not artifact 11's file.** Its modules came from the v103 LLVM kernel. All non-module entries (compared by listing and content) are the same; modules are rebuilt from this kernel, plus `udl.ko`. `/init` is blob `c4366ed9...`. All 20 initramfs `.ko` files present in both differ from the old ones; the UFS modules' `.comment` says GCC 14.2.0.

## Config changes from the compiler switch (versus `build/v103-extdisp/.config`)
- Lost: `ARM64_LSUI`, `AS_HAS_LSUI` (binutils 2.44 lacks it); `CC_HAS_ALLOC_TOKEN`, `CC_HAS_COUNTED_BY(_PTR)`, `CC_HAS_RANDSTRUCT`, `CC_HAS_SANCOV_STACK_DEPTH_CALLBACK`, `HAS_LTO_CLANG`, `HAVE_CFI_ICALL_NORMALIZE_INTEGERS(_RUSTC)`, `WARN_CONTEXT_ANALYSIS`, several `RUSTC_*` capability symbols.
- Toolchain identity: `CC/AS/LD_IS_*`, version symbols, `CC_IMPLICIT_FALLTHROUGH`, `CC_MS_EXTENSIONS`, `CC_OPT_INLINE_MEMSET`, `CLANG_/GCC_SUPPORTS_DYNAMIC_FTRACE_WITH_ARGS`, `CC_NO_ARRAY_BOUNDS`, `CC_NO_STRINGOP_OVERFLOW`, `CC_HAS_MIN_FUNCTION_ALIGNMENT`, `PAHOLE_VERSION=0`.
- Intended: `INITRAMFS_SOURCE` and its `INITRAMFS_ROOT_UID/GID`, `INITRAMFS_COMPRESSION_GZIP`.

## Packing (laptop; <build-host> has no mkbootimg or avbtool)
Same commands as artifact 11. `unpack_bootimg` output differs from `boot-v103.img` only in kernel and ramdisk sizes; payloads `cmp` equal; `info_image` shows the footer (algorithm NONE); `verify_image` passes on a copy named `boot.img`.

## Test kit
`tests/extdisplay/collect.sh`, `README.md`. `sh -n` passes; run once on the laptop with `sh` (not busybox). shellcheck is not installed.
Correction to the task's expectation: `max77705_typec.c` registers no typec altmode, so no SVID `ff01` entry appears in sysfs; the evidence is dmesg and `max77705-typec/state`.
