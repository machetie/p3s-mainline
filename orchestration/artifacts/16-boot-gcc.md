# 16. Plain rescue boot image, GCC build on <build-host>

No phone contact. **Nothing here has been booted.**

## Output
`out/boot-v103-gcc.img`, 67108864 bytes (kernel 19939840, ramdisk 4354581, unpadded 24305664 plus AVB footer), appended to `out/SHA256SUMS`.

- image `7b9d9fcaa1b12d37852f17294908b292b0432741eee44483e928606a80e86f33`
- kernel in it `5a95d1a2207adaaf415e3e18823b7affa8e472c2dce980504e62a2c4f7196722`
- ramdisk `cc8d1dadedbaa9dda4de36e6ac68983610c50ae25420fd758d44a121a5c585b9`

## Build
<build-host> `build/v103-rescue-gcc/` (`build.sh`, `build.log`, `config.laptop`), a copy of the extdisp `build.sh` (artifact 14) with: `src/wt-v103` at `4e96a5b7b`, base config = laptop `build/v103-rescue/.config` with `INITRAMFS_SOURCE=""` for pass 1, no cpufreq or DTB override, no modules tarball.
`MAKE_EXIT=0`, 0 lines matching `warning` in `build.log`, GCC 14.2.0 / binutils 2.44, `KREL=7.3.0-p3s-rescue+`, built-in DTB `exynos2100-p3s`. `.ko` files unchanged by pass 2.
Packing on the laptop with the artifact 11 mkbootimg and avbtool commands.

## Config changes from the compiler switch (`diffconfig config.laptop .config`)
No `INITRAMFS_*` lines differ.
- Feature lost: `ARM64_LSUI`, `AS_HAS_LSUI` (binutils 2.44).
- Removed capability/toolchain symbols (were y): `AS_IS_LLVM`, `CC_IS_CLANG`, `LD_IS_LLD`, `CC_HAS_ALLOC_TOKEN`, `CC_HAS_COUNTED_BY`, `CC_HAS_COUNTED_BY_PTR`, `CC_HAS_MULTIDIMENSIONAL_NONSTRING`, `CC_HAS_RANDSTRUCT`, `CC_HAS_SANCOV_STACK_DEPTH_CALLBACK`, `CLANG_SUPPORTS_DYNAMIC_FTRACE_WITH_ARGS`, `HAS_LTO_CLANG`, `HAVE_CFI_ICALL_NORMALIZE_INTEGERS(_RUSTC)`, `WARN_CONTEXT_ANALYSIS`, `RUSTC_CLANG_LLVM_COMPATIBLE`, `RUSTC_HAS_{FILE_AS_C_STR,FILE_WITH_NUL,SPAN_FILE,SUSPICIOUS_RUNTIME_SYMBOL_DEFINITIONS,UNNECESSARY_TRANSMUTES}`.
- Removed symbols that were n (no effect): `AUTOFDO_CLANG`, `CFI`, `KSTACK_ERASE`, `LTO_CLANG_FULL`, `LTO_CLANG_THIN`, `LTO_CLANG_THIN_DIST`, `PROPELLER_CLANG`, `RANDSTRUCT_FULL`.
- Added: `AS_IS_GNU`, `CC_IS_GCC`, `LD_IS_BFD`, `CC_HAS_MIN_FUNCTION_ALIGNMENT`, `CC_NO_ARRAY_BOUNDS`, `CC_NO_STRINGOP_OVERFLOW`, `GCC_SUPPORTS_DYNAMIC_FTRACE_WITH_ARGS` (y); `DEBUG_SECTION_MISMATCH` (n).
- Host-tool absences on <build-host>, not GCC effects: `PAHOLE_VERSION` 132 to 0, `RUSTC_VERSION`, `RUSTC_LLVM_VERSION`, `RUSTC_LLVM_MAJOR_VERSION` to 0.
- Values: `AS_VERSION`, `LD_VERSION`, `CLANG_VERSION`, `GCC_VERSION`, `LLD_VERSION`, `CC_VERSION_TEXT`, `CC_IMPLICIT_FALLTHROUGH`, `CC_MS_EXTENSIONS`, `CC_OPT_INLINE_MEMSET`.

## Checks (`info_image`/`verify_image` on the scratch `boot.img` that was copied to `out/`)
- `unpack_bootimg` output differs from `boot-v103.img` only in kernel and ramdisk sizes; payloads `cmp` equal to the <build-host> `Image` and `initramfs.cpio.gz`; the cpio.gz is inside the kernel (offset 14110316).
- `info_image`: algorithm NONE, partition `boot`, image size 67108864. `verify_image` passes on a copy named `boot.img` (see artifact 11).
- cpio: same 245 names as the clang one; non-module regular files identical (`/dev/console` not extracted, no root). Modes, owners, symlink targets and `/dev/console` were not compared. `/init` blob `c4366ed98eaaba8f4ee8af170dff2d99bb36d93e` (b35408fd2; loads UFS when the gadget is unavailable).
- Modules: 20 `.ko` (4 UFS, 16 in the tree), each equal to this build's stripped output, none equal to the clang one. All vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, the same release as the kernel banner; UFS `.comment` says GCC 14.2.0.

The clang modules carry the same vermagic string, so vermagic alone does not tell the two builds apart.
