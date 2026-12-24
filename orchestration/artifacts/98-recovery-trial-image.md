# 98. Recovery trial images (kernel v103-merged9-hs)

Built on the laptop. No phone contact. **Neither image has been booted or flashed; whether S-Boot accepts either from `recovery` is unknown.**

## Images (`out/`)
| File | Size | sha256 |
|---|---:|---|
| `recovery-v2-merged9-hs.img` | 67108864 | `f729bb6a896fc6aa7259f29d4f52cf50fb371fa3fc13bfd7c5ccb75304285775` |
| `recovery-v3-merged9-hs.img` | 67108864 | `809e07b6616a7e5a15f2bf55d23ac4b85cded843b487253f49d8bc115ae6e3ad` |

## Stock `recovery.img` header (HZC2-XSA)
Header v2, header size 1660, page size 4096, base 0, kernel 0x80008000, ramdisk 0x84000000, second 0 (size 0), tags 0x80000000, dtb 0x80000000, os 11.0.0, patch 2026-01, board `SRPTH19D019RU`, cmdline `androidboot.selinux=permissive loop.max_part=7`, kernel 29469184, ramdisk 25818498, dtb 389940, recovery_dtbo 2356536.

## Header comparison (raw fields, stock vs v2)
| field | stock | v2 | same |
|---|---|---|---|
| magic | ANDROID! | ANDROID! | yes |
| kernel_size | 29469184 | 25805312 | NO |
| kernel_addr | 0x80008000 | 0x80008000 | yes |
| ramdisk_size | 25818498 | 4518476 | NO |
| ramdisk_addr | 0x84000000 | 0x84000000 | yes |
| second_size | 0 | 0 | yes |
| second_addr | 0x0 | 0x0 | yes |
| tags_addr | 0x80000000 | 0x80000000 | yes |
| page_size | 4096 | 4096 | yes |
| header_version | 0x2 | 0x2 | yes |
| os_version/patch | 0x160001a1 | 0x160001a1 | yes |
| board_name | SRPTH19D019RU | SRPTH19D019RU | yes |
| cmdline | androidboot.selinux=permissive loop.max_part=7 | androidboot.selinux=permissive loop.max_part=7 | yes |
| id | 584e72b088f26837a2ea2c550c6b9f511f2c82d4 | 238475ab1b6ad81c5be7cf373558bc1396fc1927 | NO |
| extra_cmdline |  |  | yes |
| recovery_dtbo_size | 2356536 | 2356536 | yes |
| recovery_dtbo_offset | 0x34bc000 | 0x1cee000 | NO |
| header_size | 1660 | 1660 | yes |
| dtb_size | 389940 | 389940 | yes |
| dtb_addr | 0x80000000 | 0x80000000 | yes |

`recovery_dtbo_offset` and `id` differ because they are derived from the payload sizes and contents. `dtb` and `recovery_dtbo` are byte-identical to stock.

## SEANDROIDENFORCE and tail
| Image | Page-aligned payload end | Marker | What follows | vbmeta offset / size | Original size |
|---|---:|---|---|---|---:|
| stock recovery | 58048512 | 58048512 | 784 more bytes of Samsung `SignerVer03` block (800 bytes with the marker), zeros to 4K | 58052608 / 2112 | 58049312 |
| our boot-v103-merged9-hs | 30334976 | none | vbmeta | 30334976 / 512 | 30334976 |
| recovery v2 | 33087488 | 33087488 | zeros to 4K | 33091584 / 512 | 33087504 |
| recovery v3 | 30334976 | none (as boot) | vbmeta | 30334976 / 512 | 30334976 |

## Differences from stock (v2)
- Kernel and ramdisk are ours; recovery_dtbo offset and header id follow from that.
- Only the 16 marker bytes were appended. The rest of the `SignerVer03` block was not copied.
- AVB: algorithm NONE, unsigned, avbtool 1.4.0. Stock is SHA256_RSA4096 (avbtool 1.1.0); stock vbmeta chains `recovery` to an RSA4096 key (91-reboot-mode.md section 6).
- v3 image: header v3, so no dtb, recovery_dtbo, board name or load addresses at all.

## Commands (`W` = working dir, `P` = project root; script as run)
Inspection, run first from `W` (it creates the `stock/` directory the script reads):
```sh
unpack_bootimg --boot_img $P/stock/HZC2-XSA/recovery.img --out stock --format=mkbootimg
unpack_bootimg --boot_img $P/stock/HZC2-XSA/recovery.img --out stock
unpack_bootimg --boot_img $P/out/boot-v103-merged9-hs.img --out v3
for f in $P/stock/HZC2-XSA/recovery.img $P/out/boot-v103-merged9-hs.img; do grep -boa SEANDROIDENFORCE $f; avbtool info_image --image $f; done
```

Build script:
```sh
set -euo pipefail
P=/home/<user>/s21Ultra
W=<scratchpad>/recov
cd $W
S=$P/stock/HZC2-XSA/recovery.img
B=$P/out/boot-v103-merged9-hs.img
sha256sum $S $B | tee inputs.before
args=(--header_version 2 --os_version 11.0.0 --os_patch_level 2026-01 --pagesize 0x00001000 --base 0x00000000 --kernel_offset 0x80008000 --ramdisk_offset 0x84000000 --second_offset 0x00000000 --tags_offset 0x80000000 --dtb_offset 0x0000000080000000 --board SRPTH19D019RU --cmdline 'androidboot.selinux=permissive loop.max_part=7' --dtb stock/dtb --recovery_dtbo stock/recovery_dtbo)
# reproduce stock payload
mkbootimg "${args[@]}" --kernel stock/kernel --ramdisk stock/ramdisk -o stock-repro.img
cmp -n 58048512 stock-repro.img $S && echo "STOCK REPRO identical (58048512 bytes), size $(stat -c %s stock-repro.img)"
# v2
mkbootimg "${args[@]}" --kernel $P/out/Image-v103-merged9-hs --ramdisk $P/out/initramfs-merged9.cpio.gz -o v2.img
echo "v2 unsigned $(stat -c %s v2.img)"
printf SEANDROIDENFORCE >> v2.img
SALT2=$(sha256sum v2.img | cut -d' ' -f1); echo "v2 salt $SALT2"
avbtool add_hash_footer --image v2.img --partition_size 67108864 --partition_name recovery --algorithm NONE --salt $SALT2 --rollback_index 0
# v3
cp $B v3r.img; chmod u+w v3r.img
avbtool erase_footer --image v3r.img
echo "v3 erased $(stat -c %s v3r.img)"
SALT3=$(sha256sum v3r.img | cut -d' ' -f1); echo "v3 salt $SALT3"
avbtool add_hash_footer --image v3r.img --partition_size 67108864 --partition_name recovery --algorithm NONE --salt $SALT3 --rollback_index 0
for o in recovery-v2-merged9-hs.img recovery-v3-merged9-hs.img; do test ! -e $P/out/$o; done
cp v2.img $P/out/recovery-v2-merged9-hs.img
cp v3r.img $P/out/recovery-v3-merged9-hs.img
```

Verification per image:
```sh
unpack_bootimg --boot_img $P/out/recovery-$v-merged9-hs.img --out chk-$v   # then sha256 of kernel/ramdisk
grep -boa SEANDROIDENFORCE <image>
avbtool info_image --image <image>
cp <image> vf-$v/recovery.img && (cd vf-$v && avbtool verify_image --image recovery.img)
```

## Results
- Feeding the unpacked stock parts and the printed arguments to mkbootimg reproduces the first 58048512 bytes of stock exactly.
- Kernel in both images = `out/Image-v103-merged9-hs` (sha256 `93fbb4b15f691a7b221fda902a8022ac944209fbf814a8a1c0d02a5957e4792e`); ramdisk = `out/initramfs-merged9.cpio.gz` (`7c36a84092a2230abeb07165a76f27a522e861543c70c150611615ba73413741`). Both also equal those inside the boot image.
- Both: partition name `recovery`, algorithm NONE, `verify_image` passes on a copy named `recovery.img`.
- v3 after `erase_footer` gives the same salt and digest as the `boot` footer.
- Input boot and stock recovery images unchanged (sha256 checked before and after).

## Not verified
Bootloader acceptance of either image, the unsigned footer or the missing signer block; behaviour of S-Boot applying `recovery_dtbo`; anything on hardware.
