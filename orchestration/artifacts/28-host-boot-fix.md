# 28. UFS load with a USB-C monitor attached at boot (b35408fd2)

**The fix is already in every `out/boot-*.img`. Nothing was built or packed and the tree was not committed. Nothing was booted and the phone was not contacted.**

## The fix
Upstream `b35408fd2` (omnipha #255) touches two files:
- `p3s-rescue/initramfs/init`: `load_ufs_modules` and `p3s-blockmap` ran only when `GADGET_STATUS=0`. In USB host role there is no UDC (status 2), so UFS never loaded and `p3s-root` was never found. The fix runs both unconditionally and logs `gadget unavailable (stage=N); loading UFS modules anyway so rootfs can boot`.
- `p3s-rescue/scripts/verify.sh`: asserts the guard is gone. It is not part of the image.

No kernel source or DT change.

## What was already present
| Where | State |
|---|---|
| `build/v103-rescue/work/fix/p3s-rescue/initramfs/init` (what builds embed, artifact 11; also `packaging/b35408fd2-init.patch`) | byte-identical to b35408fd2's `init`, sha256 `73a358f70935...` |
| `boot-v103`, `-gcc`, `-extdisp`, `-extdisp-hs`, `-extdisp-wd`, `-extdisp-wd-hs` `.img` | each contains two gzip cpio archives; `/init` in all is `73a358f70935...` with the new log line |
| <build-host> `build/v103-extdisp-wd-hs/x/init` | same hash |
| `src/wt-extdisp` (`3de0e3647`) `init` and `verify.sh` | **not fixed**: `init` equals `b35408fd2^` |

`CONFIG_INITRAMFS_FORCE=y`, so the embedded initramfs is the one used. `build-wd.sh` takes `/init` from the v103 cpio and never reads the tree's copy, so a commit plus rebuild would embed the same file. That is why no `-wd2` build, `p3s_dp` rebuild or `SHA256SUMS` line was made.

## Would a boot with the monitor still stall?
Not at this gate. Whether it stalls somewhere else is unknown.

No log of a failed host-role boot of our images was found (`grep -a` over `research/`, `tests/`, `backups/`, `orchestration/`, `plans/`; no ramoops, pstore or pmsg files in the first three). The fixed `init` also has no recorded successful host-role boot (artifact 07, line 34). A `heimdall --resume` flash may report success and not land (artifact 07, line 82). The symptom as described matches upstream #255, which artifact 07 records on an unmerged upstream build. If it was seen on this phone, first check which image is actually in BOOT and keep the pstore log.

Host-role path in the embedded init, from the source (`p3s-rescue` in `wt-extdisp` does not differ from v103 `4e96a5b7b`):
1. Gadget setup waits for a UDC: 10 tries, 0.5 s apart, then status 2. No NCM, no dropbear.
2. Boot menu, 5 s, default `rootfs`.
3. UFS modules load.
4. `switch_root` waits up to 20 steps (about 20 s) for `p3s-root`, then falls back to rescue.

Other things that could look like a stall (none confirmed):
- **Menu picks rescue.** It reads `gpio-keys` and any input device that advertises volume keys, which can include a USB keyboard or hub device already enumerated. It needs an actual volume-down press, so a monitor alone is unlikely to do it.
- **After `switch_root`** (artifact 23, lines 130-131 and 166): getty on `ttyGS0` with no USB host may hang PID 1; a dock's `enx*` adapter gets 198.51.100.2 and no DHCP.
- **USB storage on the hub.** `USB_STORAGE` and `BLK_DEV_SD` are built in, so a stick or card reader can take `sda` before UFS. The rootfs lookup is not tied to `sda`: `p3s-find-userdata` scans all block devices for GPT `PARTNAME=userdata` (it fails if a second disk has one too). `init` only uses the presence of `sda` to decide when to run `p3s-blockmap`, which also scans all devices. So a normal stick should not break the lookup.
- **UFS itself fails** (`UFS insmod ... failed`), or `p3s-root` appears later than the 20 s window.

## Test on the phone (lead; none of this has been run)
Image: `out/boot-v103-extdisp-wd-hs.img` (sha256 `430a91cb1fd0014424290bf5cbcadc2cde6f48e16d344c5eb0984744d7a73413`, matches `SHA256SUMS`) with `modules-v103-extdisp-wd.tar.xz`. Follow artifact 25 step 0 before installing the tarball.
1. With only the monitor attached (no USB storage), power on and do not touch any keys. There is no USB SSH or ACM in host role, so watch the phone screen. `init` also starts a shell on the screen console, so a USB keyboard on the hub should allow `dmesg | grep p3s-rescue`, `lsmod` and `ls /sys/class/block`. Video is not expected on the monitor at boot.
2. Expected lines, in order: `USB stage 2: no UDC present`, `boot menu: rootfs mode selected`, `gadget unavailable (stage=2); loading UFS modules anyway`, `UFS modules loaded`, `switch_root: found ... p3s-root`.
3. Where it stops says which case it is:
   - no `gadget unavailable` line although stage is not 0: the image in BOOT is not one of these;
   - `gadget unavailable` but no `p3s-root`: UFS probe or timing;
   - `executing switch_root` followed by nothing useful: rootfs userspace, not this fix.
4. Afterwards, unplug the monitor, reboot with the port in device role and save `/sys/fs/pstore` (`pmsg-ramoops-0`, `console-ramoops-0`). Whether RAM survives a reset on this phone is unknown (artifact 25).

## Follow-up (not done)
The tree is out of step with the images: a fresh initramfs built from `src/wt-extdisp` would lose the fix. `git cherry-pick b35408fd2` on `extdisp` should apply cleanly to `init` and `verify.sh` (`init` matches the upstream parent; not tried).
