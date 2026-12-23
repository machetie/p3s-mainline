# 68. Sound through the DisplayPort monitor over PL330 (no ABOX)

2026-12-23. **Built only. The phone was not contacted; nothing was flashed, booted or loaded.**
Labels: **[V]** read in source or measured on a build here, **[I]** inferred, **[A]** assumed.

## 1. Feasibility: yes, a plain PL330 channel
Stock does not route DP audio through ABOX. `S/` = `exy2100/android_kernel_samsung_universal2100`,
`F/` = `FlopKernel-Series/flop_exynos2100_kernel` (both at HEAD).

| Fact | Evidence |
|---|---|
| DP0 audio DMA is `dmas = <&pdma0 0x1c>`, FIFO `0x10ab5818` (DP1: `0x1d`, `0x10ab6818`) | [V] `S/arch/arm64/boot/dts/exynos/vendor/exynos2100-audio.dtsi:854-869` |
| The DAI links name `displayport_adma` as CPU and `dp_dma0` as platform, no ABOX in them | [V] vendor p3s DT `p3s_eur_openx_w01_r22.dts:2702-2716` |
| The PCM driver is self-contained: memory to FIFO, 4-byte wide, burst = width*channels/32, cyclic | [V] `S/sound/soc/samsung/dp_dma.c`: `dma_hw_params`, `dma_enqueue`; no ABOX reference in the file |
| Order: audio enable, DMA start, then `DMA_REQ_GEN_EN`; stop: request off, DMA stop, disable | [V] `dp_dma.c` `dma_trigger`; `F/drivers/video/fbdev/exynos/dpu30/displayport_drv.c:2475-2525` |
| Register sequence, InfoFrame, channel map | [V] `F/.../dpu30/cal_2100/displayport_reg.c`: `displayport_audio_enable` (l.2141), `_disable` (2161), `_wait_buf_full` (2173), `set_audio_infoframe` (1616) |
| 48 kHz M/N: Maud 4971 (1.62G) or 2983 (2.7G), Naud 32768; master 48000 / link_clock/2 | [V] same file l.109-141 |
| PDMA0 at `0x1a510000`, SPI 38, gate `GATE_PDMA_QCH` | [V] `vendor/exynos2100.dts:440-470`, `include/dt-bindings/interrupt-controller/exynos2100.h:56` |
| The S10e (9820) does the same with request 28 and the same offsets on mainline `pl330` | [V code] `pulpoff/linux-beyond0lte mobian/modules/s10e-dp-audio/s10e_dp_audio.c` (GPL-2.0-only), `dp-audio.dtso`; that it plays is its claim |

Differences from the S10e [V]: the 2100 `pdma0` has Samsung extensions (`dma-arwrapper`, `dma-awwrapper`,
`dma-instwrapper`, `#dma-multi-irq`). The vendor `pl330.c` uses the wrappers to supply address bits 35:32
(l.1830-1832, 2257). Mainline never writes them, so buffers and microcode must be below 4 GB (mainline's default
32-bit mask) and the wrappers must hold 0, their assumed reset value [A]. One interrupt line is listed; that it
carries all events is [I].

## 2. What was built
| Piece | Content |
|---|---|
| `dp/p3s_dp/p3s_dp.c`, `.h` | exported `p3s_dp_audio_{ready,prepare,trigger,off,set_lost,edid}`; register writes go through `wr1` (undo table), under `dp.lock`; `trigger` uses its own spinlock. Video stop (`video_stop`, `decon_shutdown`) stops audio first and tells the client |
| `dp/p3s_dpaudio/` | card `P3SDP` ("p3s DisplayPort audio"), PCM 0, **48 kHz, 2 ch, S16_LE only**, jack "HDMI/DP"; `bist=1` = controller's own tone, no card, no DMA |
| `patches/dp-audio/0001-...patch` | fixed 26 MHz `apb_pclk` stub, `dp-audio@1a510000` container with `dmas = <&pdma0 28>` and `pdma0` |
| `out/extmods-dpaudio/` | `p3s_dp.ko`, `p3s_dpkms.ko`, `p3s_dpaudio.ko`, build logs, `SHA256SUMS` |

Deviations and choices:
- `CONFIG_SND_DMAENGINE_PCM` is off in merged6 (no `snd_dmaengine_pcm_*` in `Module.symvers`) [V], so the driver
  uses `dmaengine` directly with a plain `snd_card`, no ASoC. No config change needed.
- `CONFIG_OF_OVERLAY` is off [V], so the node needs a **new DTB, that is a new boot image** (the DTB is embedded
  in `Image`). Not built here. The patch passes `git apply --check` on `wt-merged6`; if a newer branch is used,
  apply it there.
- The container is deliberately not `simple-bus`: PDMA0 gets no device until `p3s_dpaudio` calls
  `of_platform_populate`. A bad clock or a secure-only block then hits at `insmod`, not at boot [I].
- EDID is only logged; the format is fixed. The saved monitor EDID (`dp/results/monitor.edid`) advertises LPCM,
  2 channels, rates `0x7f` (32-192 kHz), sizes `0x7` (16/20/24 bit) [V].

### Does PDMA0 disturb anything?
- Vendor users of its other request lines: USI DMA on 0x00-0x0b, 0x0e-0x19, 0x1e, 0x1f (`vendor/exynos2100-usi.dtsi`, from l.1213)
  and DP1 (0x1d) [V]. Our DT has no other `dmas` user (artifact 61) [V], so no other driver will ask for a channel.
- It is the peripheral DMA (`SPDMA`, `PDMA_VTS` are separate). Stock drives it from the non-secure kernel; mainline
  and vendor choose secure/non-secure transfers from the same manager status bit [I].
- The gate is in CMU_BUS1 (`0x1a400000`), which has no mainline driver: **whether the clock runs is unverified** [A].
- A DMA firewall (S2MPU) blocking PDMA0 is not ruled out [A].

### Video unchanged without the audio module
- Source: `p3s_dp` diff is additions only (0 removed lines) [V]. The two calls in video paths reach `audio_kill()`,
  which returns at once unless `dp.audio_on`, set only by `p3s_dp_audio_prepare()` [V].
- Object code is not identical: 29 of 80 old functions differ (struct grew, `video_stop` split/inlining), so this
  rests on the source diff, not on the disassembly.
- `p3s_dpkms.ko` is byte-identical to merged6's (`00cc838a1aee05b9...`) [V].

## 3. Build evidence
| Check | Result |
|---|---|
| Three modules, `W=1`, against `build/v103-merged6-hs` (<build-host> `dp-dpaudio/`) | rc=0, 0 warnings |
| vermagic | `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64` (same as merged6) |
| `checkpatch --strict` | `p3s_dpaudio.c`: 0 errors, 0 warnings, 0 checks. `p3s_dp.c` diff: only "missing commit description" |
| DTB with the patch (`exynos2100-p3s-hs`) | dtc rc=0, no message for the new nodes; `git apply --check` OK |

## 4. On-phone test list (lead)
Stop at any step on: **monitor picture lost or corrupted**, a reboot, a hang, `SError`, a `pl330` fault or
"DMA channel" error. Arm the watchdog and have a serial/SSH log running (`dmesg -w`). Keep volume on the monitor low.

**Step A: link side only, current merged6 image (no new DTB).** Load the new `p3s_dp.ko` + `p3s_dpkms.ko`
(reboot or unload the old ones), bring the desktop up on the monitor, then `insmod p3s_dpaudio.ko bist=1`.
- Expect a continuous tone from the monitor (its volume up, input showing the phone), picture unchanged.
- Log: `p3s_dp: audio: 48000 Hz 2ch 16 bit, link ... kHz, test sine` and `audio: 001c = ...` register lines.
- `rmmod p3s_dpaudio` must stop the tone (`audio stopped`). If there is no tone, do not go on to DMA.

**Step B: new boot image with the DT patch.**
1. Boot; confirm video still works with no audio module. `dmesg | grep -i pl330` must be empty.
2. Optional read-only pre-check with the desktop running (`busybox devmem` or a `/dev/mem` mmap):
   `0x1a4020bc` (PDMA ACLK gate) and `0x1a40310c` (PDMA QCH). Record them; a gate with bit 21 clear and no
   automatic gating is a reason to stop [I]. Reading CMU_BUS1 is assumed safe.
3. `insmod p3s_dpaudio.ko`. Expect `dma-pl330 1a510000.dma-controller: Loaded driver for PL330 DMAC-...` with 8
   channels, 32 peripherals, then `p3s-dpaudio ...: card P3SDP, DMA dma...chan...`, `jack in`.
4. `aplay -l`: `card N: P3SDP [P3SDP], device 0: DisplayPort`.
5. `speaker-test -D plughw:P3SDP,0 -c2 -r48000 -F S16_LE -t sine -l 1` (stop PipeWire's use of the card first
   if "busy"). Left then right tone from the monitor, ends without `-EIO`. Log: `sink audio: ...`,
   `audio: ...`, `audio stopped`.
6. Unplug/replug or blank the monitor while playing: the stream should end with an xrun, no crash; after the
   picture returns it must play again.
7. `rmmod p3s_dpaudio; insmod` again once.

Reading failures: `write error: Input/output error` after about 10 s = DMA gets no requests or PL330 is stuck
(check `/proc/interrupts` for SPI 38); plays in time but silent = InfoFrame/channel status or monitor volume.

## 5. PipeWire
`p3s_dpaudio` creates a normal ALSA card, so udev announces it and WirePlumber's ALSA monitor in the running root
service should add it without a restart [A, untested]. With no UCM profile expect a generic stereo profile and a
sink named after "p3s DisplayPort audio"; check `wpctl status`, then `wpctl set-default <id>` and
`pw-play some.wav`. `prepare` succeeds without a monitor (so the card can be probed) and playback then fails at
start with `ENODEV`; the jack shows whether video is up. If PipeWire offers only "Off", add a WirePlumber rule
or `pw-cli`/`api.alsa.path = "hw:P3SDP,0"` node.

## 6. Not done / open
Nothing was run on hardware. No 44.1 kHz, 24-bit or multichannel. No suspend handling. No boot image built.
The DT patch touches `exynos2100-p3s.dts`, which merged6 already has uncommitted changes in.
