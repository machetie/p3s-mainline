# 22. Accelerated graphics + niri on SM-G998B (p3s)

Kernel 7.3.0-p3s-rescue+ (the lead rebooted into a new build with cpufreq/schedutil at 17:18; all GPU work below is after that reboot). **Status: PARTIAL. Stopped during the Mesa build: the phone became unreachable.**

## 1. GPU bring-up: OK
`p3s-gpu-init --target 1..4` one stage at a time, all rc=0. Logs `/root/gfx/stage{1..4}.log`.
`mali-g78 id 0x9202 major 0x0 minor 0x1`, shader_present 0xee0cee, coherency=0, `Initialized panfrost 1.6.0 ... minor 0`. No faults.
Nodes: card0 + renderD128 = panfrost; card1 = simpledrm (`chosen:framebuffer`, connector `Unknown-1`, 1440x3200).

## 2. Baseline, stock Mesa 26.3.2-arch1.2: llvmpipe
`eglinfo -B` (gbm, surfaceless, device) and `/root/gfx/gbmprobe` report `llvmpipe (LLVM 23.1.7)`; `MESA-EGL: warning: egl: failed to create dri2 screen`. No GPU acceleration (model 0x9202 missing).

## 3. Patched Mesa: source patched and configured, build NOT finished
Source `/root/gfx/mesa` (tag mesa-26.3.2, commit 959338a325b2). Extra build packages: `pacman -S --needed libclc spirv-llvm-translator` (mesa stayed at 26.3.2-2).

Diff (the G78 entry is identical in phonewave and droidloom; droidloom's extra G710 line was left out, not our hardware; the kernel tree's 25.0.7 patch targets the old `pan_props.c` table):
```
--- a/src/panfrost/model/pan_model.c
+++ b/src/panfrost/model/pan_model.c
@@ -90,6 +90,8 @@
+   VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G78",    "G78", MODEL_ANISO(ALL),  MODEL_TB_SIZES(16384,  8192),
+                                              MODEL_RATES_X(2, 4, 8,  32,  32, 8)),
    VALHALL_MODEL(PAN_PROD_ID(9, 2, 4), 0, "G68",    "G78", ...
```
Configure (rc=0; panfrost needs CLC at build time, so LLVM is enabled but not for the draw module):
```
meson setup build -Dprefix=/opt/mesa-g78 -Dlibdir=lib -Dbuildtype=release -Dgallium-drivers=panfrost -Dvulkan-drivers= -Dplatforms=wayland -Degl=enabled -Dgbm=enabled -Dgles2=enabled -Dglvnd=enabled -Dglx=disabled -Dllvm=enabled -Ddraw-use-llvm=false -Dvideo-codecs= -Dgallium-va=disabled -Dbuild-tests=false
```
Nothing is installed in /opt/mesa-g78 yet.

## Temperatures
51-59 C idle. During `-j4` under nice: 84 C after 1 min, then 95-96 C. `/root/gfx/guard.sh` paused at 96 C (17:32:45), above the 95 C limit, and had paused/resumed before. The lead also saw 95 C and SIGSTOPped ninja/cc1/cc1plus. Last progress seen: 447/1422. New limits from the lead: `-j2`, pause at 90 C, resume below 75 C. Full log `/root/gfx/temps.log`.

## Where it stopped
After the lead's SIGSTOP, ssh to 192.0.2.187 timed out and ping lost all packets for more than 8 minutes. Cause unknown (hang, reboot without Wi-Fi, power or heat). The `-j2` restart command never reached the phone.

## Prepared on the phone, not yet run with patched Mesa
- `/usr/local/bin/mesa-g78-env` (LD_LIBRARY_PATH, LIBGL_DRIVERS_PATH, GBM_BACKENDS_PATH, __EGL_VENDOR_LIBRARY_FILENAMES under /opt/mesa-g78/lib). Verify paths after install.
- `/root/.config/niri/config.kdl`: default config + `render-drm-device "/dev/dri/renderD128"`, `output "Unknown-1" { scale 3 }`, touch `map-to-output "Unknown-1"`, spawns foot and squeekboard, hotkey overlay skipped. `niri validate`: valid.
- `/root/gfx/gbmprobe` (source `gbmprobe.c`): GBM + EGL + GLES2 triangle with pixel check. Stock Mesa: PASS but llvmpipe on both nodes; on card1 a 1440x3200 XRGB8888 scanout BO allocates (stride 5888); on renderD128 it fails (expected, render node).
- `/root/gfx/kmscube/build/kmscube` built (not run).
- `p3s-gpu-init.service` is NOT enabled (waiting for a real GPU render test).

## Resume
1. `p3s-gpu-init --target 4` after any reboot.
2. `systemctl stop mesa-guard` (the running old copy uses 95/80); if the phone did not reboot, also `systemctl thaw mesa-build; systemctl stop mesa-build`.
3. Edit guard.sh to 90000/75000 (also check at least every 60 s; it checks every 2 s), wait for <75 C, then:
   `systemd-run --unit=mesa-build --working-directory=/root/gfx/mesa -p Nice=10 /bin/sh -c "ninja -C build -j2 > /root/gfx/build.log 2>&1; echo EXIT=$? >> /root/gfx/build.log"` and `systemd-run --unit=mesa-guard /bin/sh /root/gfx/guard.sh`
4. `ninja -C build install`; then `mesa-g78-env eglinfo -B` and `mesa-g78-env /root/gfx/gbmprobe /dev/dri/renderD128` (and check loaded libs with LD_DEBUG=libs).
5. Gate: `mesa-g78-env /root/gfx/gbmprobe /dev/dri/card1` must say Mali-G78; then `timeout 10 mesa-g78-env /root/gfx/kmscube/build/kmscube -D /dev/dri/card1`. Resolve card numbers by driver first (`ls -l /sys/class/drm`).
6. niri, start (not at boot):
   `systemd-run --unit=niri-p3s -p PAMName=login -p TTYPath=/dev/tty1 -p StandardInput=tty -p StandardOutput=append:/root/gfx/niri.log -p StandardError=append:/root/gfx/niri.log -E LIBSEAT_BACKEND=logind /usr/local/bin/mesa-g78-env dbus-run-session niri --session`
   stop: `systemctl stop niri-p3s`. UNTESTED.

## Untested
Patched Mesa, hardware rendering, GBM/EGL on simpledrm with Panfrost, kmscube, niri, long-term GPU stability. An external monitor (with ILITEK touch) is being hot-plugged on the USB port; the niri test should ignore it.
