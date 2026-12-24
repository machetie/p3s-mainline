# 96. Audio: smallest path to first loudspeaker sound on p3s

2026-12-23. Source and web research only. The phone and the build host were not contacted.

Labels: **[V]** read in a source (file:line or URL), **[I]** inferred, **[A]** assumed.
"Claim" = a project says it works on its own hardware. I did not reproduce it.

Short names:

- `T/` = https://github.com/jimmycarles9991-glitch/t2s-mainline-linux/blob/main/ (S21+, same Exynos 2100; read at commit `46e6a9064340`)
- `O-audit` = https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/docs/p3s-abox-audio-audit.md (p3s, same phone; read at repo commit `c3f0fc2bf5ee`)
- `F/` = https://github.com/FlopKernel-Series/flop_exynos2100_kernel/blob/dc17ad08a8/ (vendor 5.4)
- `W/` = `src/wt-merged9/`
- `SDT` = stock DTB, `SDTO` = stock DTBO entry 7, both decompiled in the session scratchpad
  `<scratchpad>/` (`st/s.dts`, `dt/dtbo.7.dts`; not durable).
  `stock/HZC2-XSA/` holds only images. `dt/dtbo.7` is byte-identical to the data at offset 2057712 of `dtbo.img` [V].

## 0. Answer

- **First sound is realistic but not proven on p3s.** Route: the AP programs ABOX itself (RDMA -> SIFS -> UAIF2 -> CS35L41).
  The Calliope DSP is **never booted**, but the **signed `calliope_sram.bin` is still required**: two hypervisor calls
  (verify it, then grant stage-2 access) unlock DMA for the audio block.
- The t2s project reports exactly this working on both speakers of the same SoC (claim: `T/docs/AUDIO_STATUS.md`,
  `T/README.md`; the code is [V]). This overturns "speakers need the DSP / are blocked" (artifacts 55, 57, 65).
- The two calls have not been run on p3s as far as omnipha's audit shows. omnipha disassembled our hypervisor, wrote
  a module for them, then marked both DO-NOT-RUN and closed the lane. The module is already in our tree, so Stage 1 is
  build-and-run, no new boot image [I].
- Total to first tone: roughly 1,000-1,700 lines, most of it ported from t2s (GPL-2.0) [I].
- Microphones are a separate, unsolved job on this SoC.

## 1. Hardware topology

| Part | Detail | Evidence |
|---|---|---|
| Bottom loudspeaker amp | CS35L41 (chip rev A0), `hsi2c_19` 0x40, reset gpb1-0, IRQ gpm16-0; stock prefix "Right" | [V] `SDTO:12221`, `W/arch/arm64/boot/dts/exynos/exynos2100-p3s.dts:729-749`; rev A0 `O-audit` (measured) |
| Earpiece amp | CS35L41, same bus, 0x41, reset gpb1-3; stock prefix "Left" | [V] `SDTO:12267`, p3s.dts:751-771 |
| Amp supplies | VA = S2MPS23 LDO2, VP = `vbat` | [V] `SDTO` amp nodes; p3s.dts:120-127, 813 |
| Amp link | **ABOX UAIF2**, `dsp_a`, codecs (0x41, 0x40); pins gpb2-0..3 (`aud_i2s2`) | [V] `SDTO:~3652-3661`; `W/.../exynos2100.dtsi:766-777, 1632-1646` |
| Master clock | No MCLK: amps take BCLK as reference. PLL_AUD0 runs at boot setting 1179.648 MHz | [V] `W/sound/soc/samsung/p3s_cs35l40.c` hw_params; `W/drivers/clk/samsung/clk-exynos2100.c:2178` |
| DMA / mixer path | Stock routing is chosen at run time by the mixer (not read). t2s uses RDMA8 -> SIFS1 -> UAIF2 | [V code] `T/kernel/drivers/abox2100/exynos2100-abox2-core.c:35-38` |
| Microphones | 3 digital (PDM) mics DMIC1-3 on MICBIAS1-3 = LDO30 (`micbias_1p8_pmic`), through the VTS serial LIF into ABOX (t2s uses UAIF6/WDMA1) | [V] `SDTO:3217-3224`; `T/docs/AUDIO_STATUS.md` |
| Other UAIFs | Stock sound card also has BT (UAIF3) | [V] `SDTO` routing string |

No p3s wolfson/cirrus codec chip other than the two amps appears in the stock sound node [V `samsung,codec = <l r>`].
The CS40L25a in the overlay is the haptic driver, not audio [V `SDTO:829`].

## 2. What we have and what is missing

Have:
- `W/sound/soc/codecs/cs35l41*`; `CONFIG_SND_SOC_CS35L41_I2C=y` [V `build/v103*/.config`]. Amps probe.
- `W/sound/soc/samsung/p3s_cs35l40.c`: a usable machine driver (DSP_A, BCLK sysclk, channel map). Its
  `sound` node is `disabled` (p3s.dts:854-870) and its Kconfig symbol is not set in the v103 configs [V].
- DT: `abox_uaif2` node (disabled), `cmu_aud`, `pd_aud` (always-on), `aud_i2s2` pinctrl, ABOX reserved memory at
  0x88d800000, `sysmmu_aud` (disabled, `CONFIG_EXYNOS_IOMMU` unset) [V dtsi:1464-1646, p3s.dts:354].

Missing, between "amp probes" and "a card exists":
1. **Any CPU DAI / PCM driver.** Nothing in `W/` matches `samsung,exynos2100-abox-uaif` [V grep].
2. The stage-2 unlock (verify + request calls). The only HVC user in our tree is brcmfmac's `SET_S2MPU` [V grep].
3. `calliope_sram.bin` in `/lib/firmware`. We have it: `firmware-stock/from-phone/calliope_sram.bin`, 83,968 bytes,
   sha256 `ae492b5d...` [V].
4. cs35l41 cannot take 32-bit samples: `CS35L41_RX_FORMATS` is S16|S24 [V `cs35l41.h:21`], and RX word length is not
   clamped to 24. t2s needs both (`T/kernel/patches/0006`, `0007`, a few lines).
5. Enabled DT nodes and Kconfig.

## 3. Can ABOX be driven without the DSP firmware?

**Running the DSP: not needed. Possessing the signed blob: needed.** [V code, claim for the result]

What the vendor does:
- `abox_enable()` initialises the ABOX GIC and loads firmware (`F/sound/soc/samsung/abox/abox.c:3052, 3252, 3296`).
  Signed `calliope_sram.bin` is copied to SRAM 0x18e00000, then `exynos_verify_subsystem_fw("AUD", ...)` and
  `exynos_request_fw_stage2_ap("AUD")` (`F/.../abox_core.c:397-470`).
- At playback the AP sends IPC to the firmware: OPEN, SET_BUFFER, HW_PARAMS, PREPARE, TRIGGER
  (`F/.../abox_rdma.c:1749, 1490, 1498, 1591, 1610`) and gets the position back (`:1311`). The firmware runs the
  RDMA; the AP still writes routing and some DMA fields itself (e.g. burst length, `abox_rdma.c` hw_params).
- Firmware files: `calliope_{sram,dram}{,_2}.bin` in `/vendor/firmware` on the phone's vendor partition (inside
  `super`; the t2s author unpacked it with `lpunpack`, `T/docs/AUDIO_STATUS.md`). Listed in `SDT:11928-11963`;
  only `calliope_sram.bin` is `fw-signed` (`SDT:11931`).

The two calls (t2s `exynos2100-abox2-core.c:192-227`, and `T/kernel/patches/0100-t2s-intree.patch`):

| HVC | Args | Meaning |
|---|---|---|
| `0xC6000110` | (4 = AUD, fw_id 0 in the upper word), 0x18e00000, size 83968, mem 0x20000 | verify signed blob |
| `0xC6000102` | (4) | allow AUD stage-2 access |

**Why omnipha says "blocked" and t2s says "works".** omnipha extracted `harx.bin` (the EL2 hypervisor) from the phone
and disassembled it (`O-audit` §32.7, its analysis, not re-done by me):
- `SET_S2MPU` (`0xC6000100`) serves only PCIe subsystems, so `0x702` for AUD is by design. It is not on this path.
- `0xC6000110` and `0xC6000102` do handle the ABOX subsystem (4). Verify checks Samsung's signature through EL3 and
  blacklists the SRAM range from other masters; stage2 returns `0x804` unless verify succeeded first.
- The AUD S2MPU is already enabled at boot.

omnipha still did not run them (§32.3-32.18): its kernel had no ABOX bring-up (audif, resets), the EL3 half (`BL31`)
is opaque, and `PLL_AUD1` will not lock. By its own clock inventory `PLL_AUD1` feeds only DSIF and DMIC1, not the
UAIF/ABOX clocks (§32.12), so it should not matter for UAIF2 [I]. The two reports are therefore compatible [I].
t2s expects hypervisor version `0xe1200100` (`0100` patch), the same value omnipha measured on p3s [V].

**What t2s also did at boot, which its success may depend on** (`T/kernel/patches/0100-t2s-intree.patch`,
`drivers/soc/samsung/exynos-s2mpu.c`):
- a full `pd_aud` cycle: SMC `0x82000410` power down, HVC `0xC6000108` backup, power up, HVC `0xC6000108` restore.
  omnipha shows that a restore **without** a prior backup writes zeros over the live AUD S2MPU. Never call restore alone.
- ABOX GIC set-up by SMC (for the DSP) and ungating the AUD SysMMU Q-channel.
It also tries `SET_S2MPU` windows for AUD, which by the analysis above cannot succeed.

Without the unlock (t2s, claim): the stream "runs", DMA reads zeros, amps stay silent.

What is lost without the DSP, and the t2s workarounds [V code / claim]:
- Only chains without ASRC work directly (RDMA8-11 reported; 0-7 stall).
- The firmware normally starts the mixer: the AP must pulse dummy-start and SIFS/MIXP flush itself
  (`exynos2100-abox2-pcm.c`, prepare), else the sound gates or buzzes.
- Position and period interrupts come from polling with an hrtimer.
- No resampling (48 kHz), no vendor effects (SoundBooster, DAX), no compress offload, no call audio.

**SysMMU:** in t2s's tested setup the AUD SysMMU is enabled by patching mainline `exynos-iommu` for this version,
resuming it, and ungating its Q-channel clocks (`exynos2100_abox_rproc.c:1308-1348`; `0100` patch,
`drivers/iommu/exynos-iommu.c`). Their note "raw physical addresses fault to zero-fill" applies once something has
attached an empty page table. The driver also has a no-SysMMU branch using physical addresses (buffers below 4 GB),
**untested on 2100 as far as I can see**. We leave the SysMMU disabled, so that branch is plan A [I]; porting
their iommu patch is plan B. This is the largest uncertainty after Stage 1.

If the DSP itself were wanted: t2s parks it (SoC wedges about 1 s after core release). Do not go there.

## 4. Prior art

| Project | SoC | State |
|---|---|---|
| [t2s-mainline-linux](https://github.com/jimmycarles9991-glitch/t2s-mainline-linux) | 2100 | Speakers both amps, no DSP (claim, 2026-12-14); mic silent. `abox2100/` = 3,059 lines incl. 1,406 rproc we do not need [V wc] |
| [pulpoff/linux-r8s](https://github.com/pulpoff/linux-r8s) `sound/soc/samsung/exynos990-abox.c` | 990 | AP-direct playback, two CS35L40, mics via VTS LIF; calls boot firmware (claim). 2,658 lines |
| pulpoff/linux-beyond0lte | 9820 | AP-direct (artifact 58, claim) |
| nyl/exynos2400-mainline | 2400 | cited by t2s as base; DSP IPC plus a direct mode. Not opened by me |
| m1dnight x1s ABOX patches | 990 | artifact 50; not opened |
| omnipha p3s | 2100 | blocked as above; USB and BT A2DP as fallback |
| Mainline | - | no phone ABOX driver. Samsung posted an [ABOX series for ExynosAuto v920](https://lists.infradead.org/pipermail/linux-arm-kernel/2025-July/1046572.html) (automotive, DSP-based; not useful here) [V search result] |
| postmarketOS wiki | 990/2100 | S20 Ultra (z3s) page: `status_audio = N`. S21 Ultra and S21 pages exist with mostly empty status fields. "ABOX" also hits the Note9 page; its audio status and the Exynos 990 SoC page were not read in full [V raw pages, partial] |

Tensor gs101 uses AoC, a different block (artifact 50).

## 5. Routes that avoid ABOX

- The amp BCLK pins are the UAIF2 pin function. `SDT` has no legacy Samsung I2S controller node (grep for
  `samsung,i2s` / `exynos*-i2s`: 0) [V]. omnipha audited clocks, USI and pinctrl and reached the same result,
  `NO_VENDOR_FREE_HOST_I2S` (`O-audit` §32.19) [V that it says so]. No non-ABOX path to speakers or earpiece.
- Soonest sound for the owner:
  1. **USB audio** (dongle/DAC, maybe the monitor's hub): kernel ready, minutes of userspace (artifact 55). t2s saw
     one C-Media hub DAC fail (claim).
  2. **Bluetooth A2DP**: Bluetooth does not come up yet on our builds (artifact 64, HARDWARE.md:35); first suspect
     is the missing `.hcd`. No kernel audio work once `hci0` works.
  3. **DisplayPort**: built, never run, needs a new boot image (artifact 68).

## 6. Speaker safety

The direct path has **no protection**: nothing loads the amp's `spk-prot` DSP firmware or calibration. Stock relies
on them (`dsp-part-name`, `bd-max-temp`, `pwr-*` in `SDTO`). We have the files
(`firmware-stock/from-phone/cs35l40-*-dsp1-spk-prot*`), but whether mainline `wm_adsp` accepts them is unverified [A].
The speaker's power rating was not found.

| Setting | Stock / binding | First test |
|---|---|---|
| Boost peak current | stock 4100 mA (`SDTO:12245, 12290`); binding 1600-4500, default 4500 (`W/Documentation/devicetree/bindings/sound/cirrus,cs35l41.yaml`) | 1600 mA [I] |
| Boost inductor / capacitor | **not in stock DT**. Vendor code sets only peak current from DT (`F/sound/soc/codecs/cs35l41.c:1593, 2025-2032`). Our 1000 nH / 15 uF (p3s.dts:741-743) is a guess, also in t2s ("UNVERIFIED") | keep. For these values the driver writes COEFF `0x2424` and SLOPE_LBST `0x7500`, which equal the chip reset defaults in `cs35l41-lib.c:29-30, 970-1050` [V], so it matches what stock leaves untouched [I] |
| Digital volume | control raw 0-913, 0.125 dB/step, 817 = 0 dB, max +12 dB (`cs35l41.c:168-171, 330`) | **raw 577 (-30 dB)** |
| Analog gain | 0-20, 0.5 dB + 1 dB/step (`cs35l41.c:171, 332`) | **0** |
| Signal | - | bottom amp only, sine about -20 dBFS, 1 s, 1 kHz |

- Set both volumes **before** the first stream and read them back. Do not rely on reset defaults.
- t2s runs raw 790 (-3.4 dB) and analog 14, without protection, "like OneUI" (claim). That is what they use, not a safe limit.
- Never play full-scale, square waves or long low-frequency tones without protection. Keep a hard ALSA ceiling and
  PipeWire volume below it. Stop on heat, distortion or an amp error interrupt.

## 7. Staged plan

General rules: arm the watchdog first (a p3s hang has meant disconnecting the battery). Do not bulk-read CMU/SFR
space: t2s reports hard hangs reading ABOX or VTS registers while the block is gated, and specific toxic CMU_VTS
offsets 0x1014 and 0x1820 (`T/docs/AUDIO_STATUS.md`). Never enable a t2s "silent reset" quirk or DSP boot.

### Stage 1: kill or prove the route (cheapest experiment)

Existing files, nothing to write:
`W/p3s-rescue/modules/p3s_calliope_spike/{p3s_calliope_spike.c,p3s_calliope_gate.h,Makefile}` and
`W/p3s-rescue/scripts/p3s-calliope-spike.sh` [V]. No new boot image if it builds against the running kernel [I].
Put `calliope_sram.bin` in `/lib/firmware` on the phone. Build with `p3s-rescue/scripts/p3s-oot-module-build.sh` (the
audit warns that raw `make M=` can recurse, §32.21). Read the wrapper's options first; it was written for omnipha's
host setup.

1. `do_sram_check=1` alone (16-byte read; omnipha measured it safe).
2. `do_verify=1 do_stage2=1` (the module refuses stage2 if verify fails). Log `a0..a3`.
3. Do **not** pass `do_pd_restore` or `pd_id_set`.

- **Pass:** both return 0. Continue.
- **Fail:** non-zero verify or stage2. This is not yet fatal: retry once after enabling the ABOX clocks the vendor
  enables first (`abox.c` about lines 3198-3234), and once with t2s's full backup/restore cycle done at boot. If it
  still fails, the route is dead for this boot chain.
- Does **not** prove DMA works; that needs Stage 2/3.
- Risk: **medium to high**. An 83,968-byte SRAM write plus closed EL2/EL3 code could hang the bus or panic; omnipha
  refused to run it. t2s did it on its own boards (claim). Not persistent. Have the watchdog running
  (`HARDWARE.md:21` says it works) and be ready to power-cycle. **The owner should agree to this before it is run.**
- Size: 0 new lines. One phone session.

### Stage 2: ABOX PCM, amps quiet

- Files: new `W/sound/soc/samsung/exynos2100-abox/` from t2s `abox2100-{core,pcm,uaif,reg.h}` (about 1,270 + 144
  lines) with rproc/DSP mode removed and the unlock folded in; clocks from our `cmu_aud` (UAIF2 mux/div/gates,
  counter clock) instead of t2s's custom divider; Kconfig/Makefile; DT node in `exynos2100.dtsi`.
- Needs a new boot image (DT; `CONFIG_OF_OVERLAY` is off, artifact 68).
- Check: card registers, `aplay` of **zeros** advances `hw_ptr` in real time, RDMA status moves, no SError.
- Risk: gated-register hang; period timer; our clock driver not producing 3.072 MHz (check `clk_summary`).
- Size: 800-1,200 lines changed/ported [I].

### Stage 3: first tone

- Files: two small patches to `cs35l41.{c,h}` (S32 RX, RX WL <= 24); `p3s_cs35l40.c` (enable; optionally match
  stock/t2s slots: earpiece slot 0, bottom slot 1, ours is the other way round); p3s.dts `sound`, boost peak;
  `p3s_audio_speaker.config`.
- Check: section 6 settings read back, then a 1 s tone is heard from the bottom speaker.
- If the stream runs but is silent: DMA reading zeros. Suspects in order: unlock not effective, SysMMU
  (go to plan B: port t2s's `exynos-iommu` changes, about 100-200 lines [A], plus the Q-channel ungate), amp PLL not
  locked (read amp status over I2C), routing registers versus a stock dump.
- Risk: speaker damage (section 6). Size: 50-150 lines.

### Stage 4: usable

Earpiece, PipeWire/UCM profile with a capped volume, stop/start and suspend behaviour (pulpoff and t2s note that
ABOX must not sleep while active). Size 100-300 lines [I].

### Stage 5: protection

Load Cirrus `spk-prot` + calibration through `wm_adsp`; until then keep the cap. Size and feasibility unknown.

### Stage 6: microphones (separate project)

VTS serial LIF codec + capture DMA + LDO30 regulator. **t2s has not got a signal** (decimator idle; suspects the
VTS MCU domain or a VTS firmware). pulpoff reports mics on 990 (claim), a reference for the approach. Calls need the
DSP firmware and the modem and are not reachable by this route.

## 8. Not found / not checked

- Any run of the two HVCs on a p3s; whether EL3 accepts the signature call in our clock/reset state.
- Whether the stage-2 grant covers ordinary DRAM buffers or only the ABOX carve-outs.
- Whether physical-address DMA works on 2100 with the AUD SysMMU untouched.
- Correct boost inductor/capacitor values; speaker ratings; stock mixer paths (which RDMA/SIFS Android uses).
- That any t2s/pulpoff sound claim is true. I read code excerpts, not every file; nothing was built.
- Whether our `clk-exynos2100` can set the UAIF2 rate without t2s's custom divider.
