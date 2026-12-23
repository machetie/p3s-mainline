# Where builds run

Builds run on a separate private build host, in an unprivileged Linux container (Debian 13, 16 cores, 16 GB RAM,
100 GB disk). Log in as `<user>` at `<build-host>` with an SSH key.

- Project copy: `/home/<user>/s21Ultra` (same layout as this folder, without `build/`, `keys/`, the pristine
  mainline tree and the 8 GiB root filesystem image).
- Sync from the laptop (anchored excludes; an unanchored `keys/` once dropped the kernel's `security/keys`):
  `rsync -a --exclude /build/ --exclude /keys/ --exclude /backups/ --exclude /firmware-stock/ --exclude /src/mainline-v7.3/ --exclude /out/arch-p3s-root.img ./ <user>@<build-host>:/home/<user>/s21Ultra/`
  then on the container: `git -C src/omnipha-linux worktree repair ../wt-v103 ../wt-extdisp`
  (the sync overwrites the worktree pointers with laptop paths).
- Kernel build (GCC cross compiler, as the omnipha CI does), about 2 minutes:
  `make -C src/wt-v103 O=$HOME/s21Ultra/build/<name> ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 Image dtbs modules`
- Flashing and anything that talks to the phone stays on the laptop, where the phone is plugged in.
- Not set up there: arm64 emulation (qemu-user/binfmt, needed to build arm64 packages such as Mesa in a
  chroot). An unprivileged container cannot register binfmt itself; it would need the handler on the host.
