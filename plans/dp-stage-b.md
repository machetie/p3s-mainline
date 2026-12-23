# Plan: DP stage B, link training and a test picture on the monitor

## Where we are (measured on the phone, 2026-12-23)
Stage A works with `dp/p3s_dp/p3s_dp.c` on kernel `7.3.0-p3s-rescue+` (build dir on <build-host>:
`/home/<user>/s21Ultra/build/v103-extdisp-wd-hs`). With the monitor plugged in (pin C, orient 2):
all of `recon clk gates link iso apb canary aux phy gpio` return 0, PLL_LOCK bit 4 sets,
AUX works with `sbu_sel=0 pn_inv=1`, DPCD = `11 0a 84 01 01 00 01 81 02 00 06` (DP 1.1, HBR 2.7 Gbps,
4 lanes, enhanced framing), EDID read (1920x1080@60 148.5 MHz, also 1280x720@60; saved in
`dp/results/monitor.edid`, full log `dp/results/stage-a-dmesg.txt`).

## Goal of this slice
Add commands to the same module so the monitor shows the DP controller's built-in test pattern (BIST
colour bars) at 1920x1080@60 (fallback 1280x720@60, then 640x480@60). No DECON, no DRM: BIST needs only the
DP link block and the PHY. Scanout from DECON is a later slice; do not start it.

## Rules
- Edit only `dp/p3s_dp/p3s_dp.c` (and `stage.sh`, `Makefile` if needed). Build on <build-host> only:
  `ssh <user>@<build-host>`, rsync the `dp/p3s_dp` dir to `/home/<user>/s21Ultra/dp/p3s_dp`, then
  `make KDIR=$HOME/s21Ultra/src/wt-extdisp O=$HOME/s21Ultra/build/v103-extdisp-wd-hs`; copy the `.ko` back to
  `dp/p3s_dp/wd/p3s_dp.ko`.
- **Never contact the phone** (no ssh to 198.51.100.2 or 192.0.2.187, no adb). The lead runs it.
- Keep the existing style: one debugfs command per step, every write logged, every persistent write through
  `wr()` so `restore` undoes it, prerequisites checked with the `done` bits, reads announced before risky
  accesses. Never read or write a register whose block is not known to be clocked and out of isolation.
- Do not write the two USB link registers stage A deliberately skipped (CLKRST LINK_PCLK_SEL, LINKCTRL
  FORCE_PIPE_EN) and nothing else in the combo block except SECPMACTL: the phone's USB host (monitor hub and
  touch) runs through the same PHY block at high speed.
- Sources to port from (read these, cite function names in comments): `dp/ref/vendor/displayport_reg.c`,
  `dp/ref/vendor/displayport_drv.c`, `dp/ref/vendor/regs-displayport.h` (Samsung cal_2100, the authority for
  register meaning), `dp/ref/t2s/*` (S21+ port that reached a picture; read `DP_OUT.md` first for what
  actually worked and the traps it hit).
- Stop and report what is left after about 60 tool calls. Final message at most 200 words; details in
  `orchestration/artifacts/26-dp-stage-b.md`.

## Steps
1. Read the sources. Write in the artifact, before coding, the exact vendor call sequence from "AUX works" to
   "BIST picture": PHY rate/lane/SSC setup for the chosen link rate, lane mapping for pin C and both
   orientations, training (clock recovery then channel equalisation with TPS1/TPS2, voltage swing and
   pre-emphasis adjust from DPCD 0x206/0x207, status from 0x202-0x204), then video timing, M/N (async clock),
   BIST enable, video function enable. Note every place where t2s differs from vendor and which one you follow.
2. Add AUX DPCD write support (native write, command 0x8) next to the read path, and a `dpcdrd <addr> <len>`
   style read helper if the command parser allows arguments (extend the parser: commands may take up to three
   hex arguments).
3. `train`: set DPCD 0x100 link rate (start at HBR 0x0a, fall back to RBR 0x06) and 0x101 lane count 4 with
   enhanced framing, PHY configuration for that rate, run clock recovery and equalisation, print per-lane
   status after every iteration, stop after the DP-spec retry limits. Module params `rate` and `lanes`
   override. Returns 0 only if all lanes report CR_DONE, EQ_DONE, SYMBOL_LOCKED and interlane align.
   Leaves the link in normal (no pattern) transmit state on success.
4. `bist [mode]`: program the timing for the chosen mode (1080p60 default; 720p60; 480p), M/N, BIST colour
   bar, enable video. Print the controller's video/status registers afterwards. `bistoff` disables it.
5. `status` debugfs file: add link rate, lane count, last lane status bytes, BIST mode.
6. `restore`/unload must stop video, send DPCD 0x600 power-down best effort, and undo all register writes.
7. Update `stage.sh` usage and add `run-b.sh` (insmod with `orient` from the typec state file,
   `sbu_sel=0 pn_inv=1`, stage A commands, then `train`, `bist`), stopping at the first failure, each stage
   through `stage.sh`.
8. Build with `W=1`: exit 0, 0 warnings. Report the `.ko` sha256.
9. Artifact `26-dp-stage-b.md`: the sequence from step 1, what each command writes, what is a guess versus
   taken verbatim from vendor code, the expected dmesg on success, and the most likely failure points with
   what to try for each (lane mapping/orientation, swing levels, SSC, M/N).
