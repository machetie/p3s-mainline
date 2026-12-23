# Recipe: initramfs, Image relink and boot.img for p3s (v103 + b35408fd2), unprivileged

Status: **not run**. For Slice C. No sudo, no device access. Analysis: `orchestration/artifacts/10-packaging.md`.
No script from `p3s-rescue/` is executed; its files are only copied, compiled (`rescue-menu-keys.c`) or configure input (`localoptions.h`).

Run all blocks in one bash shell.

## 0. Variables

```sh
set -euo pipefail
export LC_ALL=C
TOP=/home/<user>/Documents/s21Ultra
SRC=$TOP/src/wt-v103                  # 4e96a5b7b1aa420a649e68da7472698141fc5875
KB=$TOP/build/v103                    # slice A output (use its real dir and make flags if it fell back to GCC)
RES=$SRC/p3s-rescue
W=$TOP/out/initramfs
DL=$TOP/toolchains/dl                 # toolchains/ belongs to slice A: coordinate
PUBKEY=/path/to/operator_key.pub      # REQUIRED, chosen by the owner; without it dropbear does not start
export SOURCE_DATE_EPOCH=1797529990   # commit time of v103, as build.sh does
test "$(git -C "$SRC" rev-parse HEAD)" = 4e96a5b7b1aa420a649e68da7472698141fc5875
test -s "$PUBKEY"
rm -rf "$W"; mkdir -p "$W"/{apk,apkroot,bbdeb,bb,dropbear,mods} "$DL/apk"
```

## 1. Downloads

| Input | URL | Check |
|---|---|---|
| Dropbear 2026.94 | https://matt.ucc.asn.au/dropbear/releases/dropbear-2026.94.tar.bz2 | sha256 from build.sh |
| BusyBox static arm64 | http://ports.ubuntu.com/ubuntu-ports/pool/main/b/busybox/busybox-static_1.37.0-7ubuntu1_arm64.deb | sha256 from build.sh |
| Arm GNU 14.2.rel1 (userspace cross gcc, static glibc) | https://developer.arm.com/-/media/Files/downloads/gnu/14.2.rel1/binrel/arm-gnu-toolchain-14.2.rel1-x86_64-aarch64-none-linux-gnu.tar.xz | sha256 from its `.sha256asc` |
| 12 Alpine v3.24 aarch64 apks | `packaging/alpine-v3.24.pins` (URL, APKINDEX `C:` checksum) | step 1b |

build.sh records no URLs; the first two URLs were chosen here (HTTP 200 on 2026-12-23) and are only trusted if the hash matches.

```sh
cd "$DL"
curl -fLO https://matt.ucc.asn.au/dropbear/releases/dropbear-2026.94.tar.bz2
curl -fLO http://ports.ubuntu.com/ubuntu-ports/pool/main/b/busybox/busybox-static_1.37.0-7ubuntu1_arm64.deb
curl -fLO https://developer.arm.com/-/media/Files/downloads/gnu/14.2.rel1/binrel/arm-gnu-toolchain-14.2.rel1-x86_64-aarch64-none-linux-gnu.tar.xz
sha256sum -c - <<'EOF'
e098034a843699200c8c977a991fff73159735bf795d5f72ef672c41a6b1ae81  dropbear-2026.94.tar.bz2
fcf50794faf920455895d7ef103d1c54b9ebf7f18d2e52982dbf3903b7769592  busybox-static_1.37.0-7ubuntu1_arm64.deb
47aeefc02b0ee39f6d4d1812110952975542d365872a7474b5306924bca4faa1  arm-gnu-toolchain-14.2.rel1-x86_64-aarch64-none-linux-gnu.tar.xz
EOF
tar -xf arm-gnu-toolchain-14.2.rel1-x86_64-aarch64-none-linux-gnu.tar.xz -C "$TOP/toolchains"
CROSS=$TOP/toolchains/arm-gnu-toolchain-14.2.rel1-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-
(cd apk && while read -r url _; do curl -fLO "$url"; done < "$TOP/packaging/alpine-v3.24.pins")
```

### 1b. Verify the apks against the pinned APKINDEX checksums

An apk is three gzip streams (signature, control, data). `C:` is `Q1` + base64(sha1(control stream)); `.PKGINFO` in control holds `datahash` = sha256(data stream).

```sh
python3 -I - "$TOP/packaging/alpine-v3.24.pins" "$DL/apk" <<'EOF'
import base64, hashlib, re, sys, zlib
for line in open(sys.argv[1]):
    url, want = line.split()
    buf = open(sys.argv[2] + "/" + url.rsplit("/", 1)[1], "rb").read()
    parts = []
    while buf:
        d = zlib.decompressobj(31); out = d.decompress(buf)
        assert d.eof, url
        used = len(buf) - len(d.unused_data)
        parts.append((buf[:used], out)); buf = buf[used:]
    assert len(parts) == 3, url
    got = "Q1" + base64.b64encode(hashlib.sha1(parts[1][0]).digest()).decode()
    assert got == want, ("control", url)
    dh = re.search(rb"datahash = ([0-9a-f]{64})", parts[1][1]).group(1).decode()
    assert hashlib.sha256(parts[2][0]).hexdigest() == dh, ("data", url)
    print("OK", url)
EOF
(cd "$DL/apk" && sha256sum *.apk | tee "$TOP/out/alpine-apk.sha256")   # record
# Cross-check: these five have the same version as build.sh, so its sha256 should match.
# A mismatch means the mirror rebuilt the package: report it.
(cd "$DL/apk" && sha256sum -c -) <<'EOF' || echo "NOTE: differs from build.sh pins"
2d8dcc3726c5401b6ec28b8632aa038810452c48df9966d067c0fc27e9ff2698  sudo-rs-0.2.15-r0.apk
7071d075262b1fdd3996e86c7955f219e00ce55e0774e54a62566c2bd11c493f  e2fsprogs-1.47.4-r0.apk
476555b7a8178a8acf7cd94e0b3d10deb12ac236b9e78e04fc1648f0a29e3ea5  e2fsprogs-libs-1.47.4-r0.apk
b8d23585a851bfc732cfb39638b5d92c88a309ba1eb52243796c69c18a978b10  libcom_err-1.47.4-r0.apk
28b12964ec10553bb853cc93fea0b6add20b29fb11573ee4e44e1392837241ce  iw-6.17-r0.apk
EOF
```

## 2. Unpack, compile userspace, apply the init fix

```sh
for a in "$DL"/apk/*.apk; do tar -xzf "$a" -C "$W/apkroot" --warning=no-unknown-keyword; done
(cd "$W/bbdeb" && bsdtar -xf "$DL/busybox-static_1.37.0-7ubuntu1_arm64.deb")
bsdtar -xf "$W"/bbdeb/data.tar.* -C "$W/bb"
BB=$(find "$W/bb" -type f -name busybox | head -1); test -n "$BB"

tar -xf "$DL/dropbear-2026.94.tar.bz2" -C "$W/dropbear" --strip-components=1
cp "$RES/dropbear/localoptions.h" "$W/dropbear/"
(cd "$W/dropbear"
 export PATH="$(dirname "$CROSS"):$PATH"   # so configure finds the cross ar/ranlib/strip
 ./configure --host=aarch64-none-linux-gnu CC="${CROSS}gcc" --prefix=/usr --enable-static --disable-zlib --disable-utmp
 make -j14 PROGRAMS="dropbear dropbearkey")
"${CROSS}gcc" -O2 -Wall -Wextra -static -s -o "$W/rescue-menu-keys" "$RES/src/rescue-menu-keys.c"

mkdir -p "$W/fix/p3s-rescue/initramfs"
cp "$RES/initramfs/init" "$W/fix/p3s-rescue/initramfs/init"
(cd "$W/fix" && patch -p1 < "$TOP/packaging/b35408fd2-init.patch")
test "$(git hash-object "$W/fix/p3s-rescue/initramfs/init")" = c4366ed98eaaba8f4ee8af170dff2d99bb36d93e
sh -n "$W/fix/p3s-rescue/initramfs/init"
```

## 3. Kernel modules (from slice A's build)

No `LOCALVERSION` is set here because slice A's release is `7.3.0-p3s-rescue+`; it must not change.

```sh
KREL=$(cat "$KB/include/config/kernel.release")
make -C "$SRC" O="$KB" ARCH=arm64 LLVM=1 INSTALL_MOD_PATH="$W/mods" INSTALL_MOD_STRIP=1 modules_install
rm -f "$W/mods/lib/modules/$KREL/build" "$W/mods/lib/modules/$KREL/source"
depmod -b "$W/mods" -a "$KREL"
mkdir -p "$W/ufs"
for m in drivers/phy/samsung/phy-exynos-ufs.ko drivers/ufs/core/ufshcd-core.ko \
         drivers/ufs/host/ufshcd-pltfrm.ko drivers/ufs/host/ufs-exynos.ko; do
  cp "$KB/$m" "$W/ufs/"; llvm-strip --strip-debug "$W/ufs/${m##*/}"
  case "$(modinfo -F vermagic "$W/ufs/${m##*/}")" in "$KREL "*) ;; *) echo "vermagic mismatch $m"; exit 1;; esac
done
for m in brcmutil brcmfmac brcmfmac-wcc; do test -n "$(find "$W/mods" -name "$m.ko")"; done
```

## 4. cpio list (same contents as build.sh)

Firmware is optional and proprietary: set `FW` to a directory holding the stock files (layout in 10-packaging.md), or leave it empty.

```sh
FW=${FW:-}
I=$RES/initramfs
L=$W/cpio.list
: > "$L"
d() { echo "dir $1 ${2:-0755} ${3:-0} ${3:-0}" >> "$L"; }
f() { test -f "$2" || { echo "missing $2" >&2; exit 1; }; echo "file $1 $2 ${3:-0755} ${4:-0} ${4:-0}" >> "$L"; }
s() { echo "slink $1 $2 0755 0 0" >> "$L"; }

for x in /bin /sbin /usr /usr/bin /usr/lib /usr/lib/security /usr/sbin /lib /lib/modules /lib/modules/p3s \
         /lib/firmware /lib/firmware/brcm /lib/firmware/brcm-p3s /etc /etc/sudoers.d /etc/pam.d /etc/systemd \
         /etc/systemd/network /home /dev /proc /sys /run; do d $x; done
d /root 0700; d /root/.ssh 0700; d /home/<user> 0700 1000; d /home/<user>/.ssh 0700 1000; d /tmp 1777

f /init "$W/fix/p3s-rescue/initramfs/init"
f /bin/busybox "$BB"
f /usr/sbin/dropbear "$W/dropbear/dropbear"
f /usr/bin/dropbearkey "$W/dropbear/dropbearkey"
for n in passwd group; do f /etc/$n "$I/etc/$n" 0600; done
for n in shells issue rescue.conf e2fsck.conf systemd/network/10-gadget.link pam.d/sudo; do f /etc/$n "$I/etc/$n" 0644; done
for n in sudoers sudoers.d/90-rescue; do f /etc/$n "$I/etc/$n" 0440; done
for n in p3s-gadget.sh p3s-pcie.sh p3s-gpu.sh; do f /usr/lib/$n "$I/usr/lib/$n" 0644; done
f /usr/bin/rescue-telnet "$I/usr/bin/rescue-telnet"
f /usr/bin/rescue-menu "$I/usr/bin/rescue-menu"
f /usr/bin/rescue-menu-keys "$W/rescue-menu-keys"
for n in blockmap flash-boot ufs-stress reboot-recovery find-userdata gadget-init go-rootfs flash-rootfs \
         pcie-init touch-probe touch-selftest gpu-init; do f /usr/sbin/p3s-$n "$I/usr/sbin/p3s-$n"; done
for n in touch-accept gpu-accept wlan-accept wlan-try; do f /usr/sbin/p3s-$n "$RES/scripts/p3s-$n.sh"; done

# Alpine payload. Paths and .so versions are discovered from the extracted apks.
A=$W/apkroot
one() { local r; r=$(find "$A" -type f -path "*/$1" | head -1); test -n "$r" || { echo "no $1" >&2; exit 1; }; echo "$r"; }
f /usr/bin/sudo "$(one bin/sudo)" 04755
f /lib/ld-musl-aarch64.so.1 "$(one ld-musl-aarch64.so.1)"
s /lib/libc.musl-aarch64.so.1 /lib/ld-musl-aarch64.so.1
s /usr/lib/libc.musl-aarch64.so.1 /lib/ld-musl-aarch64.so.1
p=$(one pam_permit.so); pd=${p#"$A"}; pd=${pd%/*}   # keep the apk path: libpam's module dir is compiled in
[ "$pd" = /usr/lib/security ] || d "$pd"
f "$pd/pam_permit.so" "$p"
f /sbin/e2fsck "$(one sbin/e2fsck)"; s /sbin/fsck.ext4 e2fsck
f /usr/sbin/iw "$(one sbin/iw)"
for lib in libpam libgcc_s libext2fs libe2p libcom_err libblkid libuuid libeconf libnl-3 libnl-genl-3; do
  r=$(one "$lib.so*"); f "/usr/lib/${r##*/}" "$r"
  while read -r l; do s "/usr/lib/${l##*/}" "$(readlink "$l")"; done < <(find "$A" -type l -name "$lib.so.*")
done

APPLETS="sh ash mount umount mkdir rmdir mknod ln ls cat cp mv rm dmesg sleep hostname ip ifconfig route
grep sed awk vi less more head tail cut tr sort kill killall pidof ps top setsid cttyhack telnet telnetd
udhcpc udhcpd nc netstat sysctl login passwd printf test chmod chown stat dd tar gzip gunzip uname env date
echo expr find xargs tee touch which timeout od nproc id whoami groups sha256sum readlink basename sync
blockdev df wc reboot devmem insmod lsmod rmmod modprobe depmod switch_root findfs mktemp mkfifo seq cmp"
for a in $APPLETS; do s /bin/$a /bin/busybox; done
s /sbin/init /init
s /sbin/switch_root /bin/busybox
echo "nod /dev/console 0600 0 0 c 5 1" >> "$L"

for m in "$W"/ufs/*.ko; do f /lib/modules/p3s/${m##*/} "$m" 0644; done
(cd "$W/mods"
 find lib/modules/$KREL -type d | sort | while read -r x; do d "/$x"; done
 find lib/modules/$KREL -type f | sort | while read -r x; do f "/$x" "$W/mods/$x" 0644; done
 find lib/modules/$KREL -type l | sort | while read -r x; do s "/$x" "$(readlink "$x")"; done)

if [ -n "$FW" ]; then
  for n in brcmfmac4389-pcie.bin brcmfmac4389-pcie.clm_blob brcmfmac4389-pcie.txt BCM.samsung,p3s.hcd; do
    [ -s "$FW/$n" ] && f "/lib/firmware/brcm/$n" "$FW/$n" 0644 || echo "firmware absent: $n"
  done
  for x in "$FW"/alt/*; do [ -s "$x" ] && f "/lib/firmware/brcm-p3s/${x##*/}" "$x" 0644; done
fi
f /root/.ssh/authorized_keys "$PUBKEY" 0600
f /home/<user>/.ssh/authorized_keys "$PUBKEY" 0600 1000

# Library closure: every NEEDED soname of every ARM dynamic binary must be in the list.
awk '$1=="file"||$1=="slink"{n=$2; sub(".*/","",n); print n}' "$L" | sort -u > "$W/names"
awk '$1=="file"{print $3}' "$L" | while read -r x; do
  case "$x" in "$A"/*) llvm-readelf -d "$x" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' ;; esac
done | sort -u > "$W/needed"
missing=$(comm -23 "$W/needed" "$W/names"); test -z "$missing" || { echo "unresolved: $missing" >&2; exit 1; }

"$KB/usr/gen_init_cpio" -t "$SOURCE_DATE_EPOCH" "$L" > "$W/initramfs.cpio"
gzip -9 -n -c "$W/initramfs.cpio" > "$W/initramfs.cpio.gz"
bsdtar -tvf "$W/initramfs.cpio" | grep -E ' (init|sbin/init|usr/bin/sudo|dev/console)( |$)'
```

`gen_init_cpio` sets uid/gid from the list, so no root or fakeroot is needed.

## 5. Embed the initramfs in the Image (mandatory)

`CONFIG_INITRAMFS_FORCE=y`: the kernel **ignores** the boot.img ramdisk. Slice A's Image (`INITRAMFS_SOURCE=""`) would boot with no `/init`. This changes `build/v103`; record slice A's Image hash first.

```sh
cp "$W/initramfs.cpio.gz" "$KB/initramfs.cpio.gz"
"$TOP/src/mainline-v7.3/scripts/config" --file "$KB/.config" --set-str INITRAMFS_SOURCE initramfs.cpio.gz
make -C "$SRC" O="$KB" ARCH=arm64 LLVM=1 olddefconfig
make -C "$SRC" O="$KB" ARCH=arm64 LLVM=1 -j14 Image
test "$(cat "$KB/include/config/kernel.release")" = "$KREL"
grep -x 'CONFIG_INITRAMFS_SOURCE="initramfs.cpio.gz"' "$KB/.config"
```

## 6. boot.img

Defaults below are those of `package-bootimg.sh`. **If the owner's stock `boot.img` is available (from stock firmware), take header version, os_version, patch level, cmdline and size from it**, as their script does:
`unpack_bootimg --boot_img stock-boot.img --out "$W/stock"` (header version must be 3; partition size = `stat -c %s stock-boot.img`).

```sh
HEADER_VERSION=3; OS_VERSION=11.0.0; OS_PATCH_LEVEL=2026-01
PARTITION_SIZE=67108864; ROLLBACK_INDEX=0
CMDLINE="androidboot.selinux=permissive loop.max_part=7"
OUT=$TOP/out/boot-v103.img

mkbootimg \
  --kernel "$KB/arch/arm64/boot/Image" \
  --ramdisk "$W/initramfs.cpio.gz" \
  --cmdline "$CMDLINE" \
  --os_version "$OS_VERSION" \
  --os_patch_level "$OS_PATCH_LEVEL" \
  --header_version "$HEADER_VERSION" \
  -o "$OUT"

SALT=$(sha256sum "$OUT" | cut -d' ' -f1)
avbtool add_hash_footer \
  --image "$OUT" \
  --partition_size "$PARTITION_SIZE" \
  --partition_name boot \
  --algorithm NONE \
  --salt "$SALT" \
  --rollback_index "$ROLLBACK_INDEX"

avbtool verify_image --image "$OUT"
avbtool info_image --image "$OUT"
unpack_bootimg --boot_img "$OUT" --out "$W/verify"
cmp "$W/verify/kernel" "$KB/arch/arm64/boot/Image"
cmp "$W/verify/ramdisk" "$W/initramfs.cpio.gz"
test "$(stat -c %s "$OUT")" = "$PARTITION_SIZE"
sha256sum "$OUT" "$KB/arch/arm64/boot/Image" "$W/initramfs.cpio.gz"
```

The Image holds one initramfs copy and the ramdisk a second; `avbtool` fails if the total does not fit the partition.
