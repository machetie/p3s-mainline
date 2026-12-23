# 58. pulpoff's repositories and Xunflash/elish-linux-tuning: what is useful for p3s

Researched 2026-12-23, read-only. Nothing built or run; the phone was not touched.
Labels: **[V]** verified in the linked file, commit or local file (a README's feature claim is a *claim*, not hardware proof), **[I]** inferred, **[A]** assumed.
Does not repeat artifact 50 (DECON2 DP driver) or 51 (vblank). Our config facts are from `build/v103-extdisp/.config`, which is **not** the running config (merged1 on <build-host> adds CMA and tickless idle). The recorded diffs (artifacts 31, 36) show no change to DMADEVICES, PL330, ENERGY_MODEL, ZRAM, LRU_GEN, UCLAMP, HZ rate or TEO [V grep]; confirm with `zcat /proc/config.gz` if the phone has it.

Short links: `B/` = https://github.com/pulpoff/linux-beyond0lte/blob/main/ , `R/` = https://github.com/pulpoff/linux-r8s/blob/main/ , `S/` = https://github.com/exy2100/android_kernel_samsung_universal2100/blob/HEAD/

## 0. What matters most
1. **Stock runs the 2100 memory clock from 421 to 3172 MHz, boot value 3172** [V `S/arch/arm64/boot/dts/exynos/vendor/exynos2100-devfreq.dtsi`: `freq_info`, `boot_info`]. We have no MIF scaling, so MIF may sit high all the time [I; not measured]. pulpoff measured the cost on a 9820 (buck1m ~130 mW at 2093 MHz, ~22 mW at 421) [claim, module comment].
2. **DP audio on 2100 does not need the ABOX DSP.** Stock feeds the DP FIFO with PDMA0 request 0x1c at 0x10ab5818 [V `S/.../vendor/exynos2100-audio.dtsi` l.849-871], and stock `sound/soc/samsung/dp_dma.c` never mentions ABOX [V grep]. pulpoff's S10e module uses the same request, and its offsets 0x505c, 0x5800, 0x5804, 0x5818 match stock 2100 [V `S/drivers/video/fbdev/exynos/dpu30/cal_2100/regs-displayport.h`]. This answers artifact 55's open question.
3. **Media playback works through ABOX without its DSP firmware** on 9820 and 990 (claim, READMEs; code [V]). This weakens "DSP clock blocked by bootloader" as a blocker for plain speaker output [I].
4. Our own `simpledrm.c` keeps the DECON0 TE trigger unmasked, so the phone display pipe probably scans out continuously even when you use the monitor [V code, I effect].
5. Our thermal passive trip is **70 C** [V `src/wt-merged/.../exynos2100.dtsi:1606`], so at 73 C idle the CPU is probably already being throttled [I]. Lower trip ladders from pulpoff would not help.

## 1. All pulpoff repositories (21) [V `gh repo list`]
| Repo | What | Last push |
|---|---|---|
| vibeos | Phone OS: GNOME on Debian, installers, apps, per-device services | 12-22 |
| linux-nabu | Xiaomi Pad 5 kernel (Snapdragon) | 12-20 |
| linux-gts4lv | Galaxy Tab S5e kernel (SDM670) | 12-20 |
| linux-surya | Poco X3 NFC kernel (SM7150) | 12-20 |
| linux-r8s | S20 FE, Exynos 990, 7.2.15 | 12-20 |
| linux-beyond0lte | S10e, Exynos 9820, 7.2.15 | 12-20 |
| gsm2sip | Android GSM-SIP gateway | 12-14 |
| wireqire | WireGuard config web service | 11-30 |
| apps-repo (fork) | webOS homebrew app repo | 11-23 |
| webos-file-manager | LG webOS file manager | 11-18 |
| webos-tesseract | webOS game port | 11-16 |
| webos-domino-chain | webOS game port | 11-16 |
| webos-brkrs | webOS game port | 11-16 |
| webos-speed-dreams | webOS game port | 11-16 |
| webos-ioquake3 | webOS game port | 11-15 |
| gsipper | GNOME SIP client | 09-20 |
| freqmon | trading bot dashboard | 09-14 |
| midiplayer | MIDI player | 04-10 |
| freqtrade (fork) | trading bot | 03-24 |
| asterisk-chan-dongle (fork) | GSM dongle channel for Asterisk | 02-28 |
| MiraTTS (fork) | text to speech | 02-08 |

Relevant: vibeos, linux-beyond0lte, linux-r8s. The three Snapdragon kernels give only habits (nabu/surya s2idle wake-source hunting; gts4lv: Bluetooth soft-block before sleep caused resets) [V README lines].

## 2. Exynos detail
"Same IP" says how it was checked. Neither tree has deep CPU idle (S10e: "C2 hangs the SoC"; r8s: "no idle states yet") [V READMEs], so we are ahead there.

**Heat lead on our side:** see the panel self-refresh row in 2.1.

### 2.1 Heat and power
| Item | Source | For 2100 |
|---|---|---|
| Lower MIF through an ACPM clock (`clk_set_rate`, only during s2idle) | [B/mobian/modules/s10e-mif-sleep/s10e_mif_sleep.c](https://github.com/pulpoff/linux-beyond0lte/blob/main/mobian/modules/s10e-mif-sleep/s10e_mif_sleep.c) | Pattern. Our `exynos2100-acpm-cpufreq.c` already calls `acpm->ops->dvfs.get_rate/set_rate` on channel 0 with cluster ids 2,3,4, so MIF=0, INT=1 follows [I]. Our `clk-acpm.c` has only a gs101 table [V] |
| ACPM clock support for another Exynos (mif, int, disp, g3d...) | r8s [422cef9d83](https://github.com/pulpoff/linux-r8s/commit/422cef9d83) | Pattern: how to add a 2100 table |
| Panel self-refresh: TE trigger starts a frame only when the picture changed | [B/drivers/gpu/drm/tiny/exynos9820-decon-kms.c](https://github.com/pulpoff/linux-beyond0lte/blob/main/drivers/gpu/drm/tiny/exynos9820-decon-kms.c), [R/.../exynos990-decon-kms.c](https://github.com/pulpoff/linux-r8s/blob/main/drivers/gpu/drm/tiny/exynos990-decon-kms.c) | Pattern; DECON offsets differ from 2100 (artifact 50). Our `simpledrm.c:931-966` deliberately **unmasks** the DECON0 TE trigger (`samsung,decon-trig`, 0x19f00030, bit 4) [V local], so the phone DECON most likely sends a frame on every TE, also with a monitor attached [I]. Masking it when the panel is idle is the matching experiment |
| Power domains with TZPC save/restore (SMC 0x82000410) for G3D, AUD | r8s [a2f0d2ebb8](https://github.com/pulpoff/linux-r8s/commit/a2f0d2ebb8) | **Nothing to take**: stock 2100 marks G3D, AUD, DPU etc. `need_smc` [V `S/.../vendor/exynos2100-pm-domains.dtsi`], and our `exynos-pm-domains.c` already does the 0x82000410 TZPC call [V local] |
| Energy model data: `dynamic-power-coefficient` 120/370/860 per core type | [R/arch/arm64/boot/dts/exynos/exynos990.dtsi](https://github.com/pulpoff/linux-r8s/blob/main/arch/arm64/boot/dts/exynos/exynos990.dtsi), [2ce2f92b9d](https://github.com/pulpoff/linux-r8s/commit/2ce2f92b9d) | Pattern. 2100 has capacities but no coefficients, and `ENERGY_MODEL` is off, so no EAS [V local]. 2100 stock values are 89 / 513 / 757 [V `S/.../vendor/exynos2100-cpu.dtsi`] |
| TMU driver | r8s [27df72e63d](https://github.com/pulpoff/linux-r8s/commit/27df72e63d) (ACPM, 990) | Nothing to take; we have `exynos_acpm_tmu` |
| Earlier thermal trips | [1999b8dfb7](https://github.com/pulpoff/linux-r8s/commit/1999b8dfb7) (65-85 C), [20c1fecfde](https://github.com/pulpoff/linux-beyond0lte/commit/20c1fecfde) (62-70 C) | Mitigation only; ours already starts at 70 |
| Touch-time GPU/CPU clock floor daemon | [vibeos boost/input-boost.c](https://github.com/pulpoff/vibeos/blob/main/boost/input-boost.c) | Portable (generic devfreq/cpufreq), but it is performance and adds heat |
| GPU devfreq to 800 MHz via ACPM, Mali-G77 | r8s [d9cbc351d7](https://github.com/pulpoff/linux-r8s/commit/d9cbc351d7), [a3a60cadd8](https://github.com/pulpoff/linux-r8s/commit/a3a60cadd8) | Performance, not heat. Our OPPs stop at 130 MHz [V]; a 2100 G3D clock id would be needed |

### 2.2 Bluetooth (pattern only: BCM4375 on UART, ours is BCM4389)
- S10e DT: `brcm,bcm4375-bt`, 3 Mbaud, shutdown gpm8-0, host-wake gpa2-3, device-wake gpg2-0 [V `B/mobian/uboot/exynos9820-beyond0lte.dts` l.624-637]. Ours: `brcm,bcm4349-bt`, device-wake **gpp14-0**, plus `samsung,clkreq-on` and clock parents [V `exynos2100-p3s.dts` l.614-634]. Board difference; nothing to copy.
- Firmware: copied from the phone's vendor partition on first boot, linked to the name the driver asks for; drivers probed earlier need a reboot [V [s10e-firstboot](https://github.com/pulpoff/linux-beyond0lte/blob/main/mobian/rootfs/usr/local/sbin/s10e-firstboot)].
- Address: the chip comes up with a default (aa:bb:cc:dd:ee:10); a service waits for a non-zero address, reads `efs/bluetooth/bt_addr`, then `btmgmt power off; public-addr; power on` [V [s10e-bt-addr](https://github.com/pulpoff/linux-beyond0lte/blob/main/mobian/rootfs/usr/local/sbin/s10e-bt-addr)]. Portable as-is (mount efs read-only, or use `debugfs`).
- Keep links over sleep (`HCI_UART_NO_SUSPEND_NOTIFIER`): [1ac7086a03](https://github.com/pulpoff/linux-beyond0lte/commit/1ac7086a03). Not useful until suspend works.
- r8s QCA6390 Bluetooth does not work [be785f69e5](https://github.com/pulpoff/linux-r8s/commit/be785f69e5).

**Our symptom, hypotheses** [I]: `hci0` in sysfs but "No default controller" means the management interface never got the controller. Either it is *unconfigured* (invalid address; our `btbcm.c` default-address list at l.124-133 has no 4389 entry [V], so less likely) or its first power-on/setup failed (UART, baud change, `.hcd`). `dmesg` decides.

### 2.3 Audio
| Item | Source | For 2100 |
|---|---|---|
| DP audio module: SST1 audio registers, PL330 request 28, ALSA card with jack, `bist=1` sine test | [s10e_dp_audio.c](https://github.com/pulpoff/linux-beyond0lte/blob/main/mobian/modules/s10e-dp-audio/s10e_dp_audio.c), [dp-audio.dtso](https://github.com/pulpoff/linux-beyond0lte/blob/main/mobian/modules/s10e-dp-audio/dp-audio.dtso) | **Same request (28) and offsets 0x505c/0x5800/0x5804/0x5818** as stock 2100 [V]; bit fields [I]. Stock `pdma0` also has `dma-arwrapper` and `#dma-multi-irq`, and stock `dp_dma` a reserved buffer (`dp_ado_rmem`); pulpoff's overlay has neither, so mainline `pl330` working unmodified on 2100 is [A]. Change: DP base 0x10ab0000; PDMA at 0x1a510000, SPI `INTREQ__PDMA`=38 [V `S/.../vendor/exynos2100.dts` l.440, `S/include/dt-bindings/interrupt-controller/exynos2100.h`]. Needs `DMADEVICES`+`PL330_DMA` (**off** in our config [V], so a new image). No PDMA gate seen in our `clk-exynos2100.c` [V grep]; assume bootloader leaves it on [A] |
| ABOX driven from the AP, DSP cores off: RDMA8, SPUS chain 8, SIFS1, UAIF2 to two CS35L40 amps | [R/sound/soc/samsung/exynos990-abox.c](https://github.com/pulpoff/linux-r8s/blob/main/sound/soc/samsung/exynos990-abox.c), [34a1f1be67](https://github.com/pulpoff/linux-r8s/commit/34a1f1be67), [f687c13c9b](https://github.com/pulpoff/linux-r8s/commit/f687c13c9b) (cs35l41 32-bit slots) | Pattern. 990 is ABOX v3.0.1; 2100 addresses and routing not compared. p3s has two CS35L41 (artifact 03) |
| UCM profiles, per-PCM format rules for WirePlumber | [vibeos image/s10e](https://github.com/pulpoff/vibeos/tree/main/image/s10e), [image/s20/ucm](https://github.com/pulpoff/vibeos/tree/main/image/s20/ucm) | Pattern once a card exists |
| ABOX refuses system sleep while active (else SError on S10e) | B/README "Stopgap" | Remember for suspend |

### 2.4 Panel, modem, sensors, charger, other
- **Panel** (beyond artifact 51): frame watchdog with stepwise recovery, DSI state read-back (0Ah/0Dh/05h), FIFO flush after a stuck packet ([e105e480a5](https://github.com/pulpoff/linux-beyond0lte/commit/e105e480a5), [04b7928bdd](https://github.com/pulpoff/linux-beyond0lte/commit/04b7928bdd), [8413c05861](https://github.com/pulpoff/linux-beyond0lte/commit/8413c05861)); simpledrm made to report a DSI connector (see next line).
- **simpledrm DSI connector**: **already in our tree**, nothing to port. `src/wt-merged/drivers/gpu/drm/sysfb/simpledrm.c:691-713` sets DSI when the framebuffer names a panel, and `exynos2100-p3s.dts:31,48-51` has `panel = <&display_panel>` [V]. If the phone shows another connector type, check which kernel and DTB it runs (mismatch with the task's problem list).
- **Modem**: our link is shared memory (artifact 48), so S10e `exynos9820-cp.c` with its userspace daemon `mobian/modem/` is the nearer pattern [I]; r8s `s5123-cp.c` is PCIe ([a1fb28ba26](https://github.com/pulpoff/linux-r8s/commit/a1fb28ba26)) and does not fit the transport.
- **Sensors**: `bcm4775_shub` ([a92f7c8be4](https://github.com/pulpoff/linux-r8s/commit/a92f7c8be4)). Stock p3s binds `ssp,BCM4773`, real chip unverified (artifact 03), so a candidate only if the chip matches.
- **Haptics**: not useful. r8s drives a MAX77705 motor ([1630a5ec1b](https://github.com/pulpoff/linux-r8s/commit/1630a5ec1b)); p3s uses a CS40L25A (artifact 03).
- **Cameras**: S10e CSIS driver + libcamera software ISP (`mobian/camera/`); p3s sensors differ (artifact 03), pattern only.
- **Charger**: MAX77705 hot-battery stop ([8b26dda0f4](https://github.com/pulpoff/linux-r8s/commit/8b26dda0f4)): worth reviewing for safety. PCA9468 is read only, so no PPS help.
- **Suspend**: `exynos9820-sleep.c`, s2idle notes (VTS pin bank stall, genpd power-on of idle domains, UFS PHY supplies). Read before touching suspend.
- **Vulkan**: none; the r8s README says Mesa's Vulkan driver does not cover that Valhall generation.

## 3. Xunflash/elish-linux-tuning
[Repository](https://github.com/Xunflash/elish-linux-tuning), all scripts and configs read (`docs/vaapi-venus.md` only partly; VA-API patch and zh-CN README skipped). Its numbers are the author's claims.
Keys: **A** = generic, applies as-is; **E** = needs an equivalent; **Q** = Qualcomm/elish only.

| Tuning (exact knob = value) | Verdict | Risk for us |
|---|---|---|
| Kconfig `PREEMPT=y`, `PREEMPT_DYNAMIC=y`, `HZ=1000` (ours: `PREEMPT_LAZY`, 250) | E, rebuild | HZ 1000 may add idle wakeups and heat |
| `SCHED_CLASS_EXT`, `EXT_GROUP_SCHED`, `DEBUG_INFO_BTF` | E, rebuild | |
| `scx_cosmos -m 4-7 -P --time-preemption` + `scx.service` | E (our clusters 0-3/4-6/7, mask fits) | **Keeps work on big cores: more heat** |
| `UCLAMP_TASK(_GROUP)`, `UCLAMP_BUCKETS_COUNT=5` (ours off) | E, rebuild | |
| `app.slice cpu.uclamp.min=35` | E | **Heat**: forces big cores |
| `user@.service` `Delegate=cpu cpuset io memory pids` | A | none |
| `session.slice AllowedCPUs=4-7 CPUWeight=300` | A | **Heat** |
| Chrome scopes `AllowedCPUs=4-7 CPUWeight=200` | A | **Heat** |
| `app.slice CPUWeight=200`; `background.slice AllowedCPUs=0-3 CPUWeight=50` | A (needs user systemd; our session is root, artifact 55, so paths differ) | background rule is harmless |
| `NR_CPUS=8`, no NUMA | A, rebuild | |
| `scx_flash` default `-I 32` blocks deep idle (repo note; not the recommended scheduler) | E | **Heat** if anyone tries it |
| `systemctl --user mask fluidsynth.service` (log storm) | A where installed | none |
| `CPU_IDLE_GOV_TEO`; service writes `teo` to `cpuidle/current_governor` | E (TEO not checked in our build) | **Risk**: changes entry pattern on our fragile PMU handshake; test only deliberately |
| Default governor `schedutil` | already ours | |
| `policy4/scaling_min_freq=710400`, `policy7=844800` (stock values); doc fallback `1766400`/`2073600` | Q values; E on `policy{4,7}` | Raised floors: **heat** |
| schedutil tunables (`rate_limit_us` etc.), cpusets via `/dev/cpuset` | not present | |
| `/sys/devices/platform/soc@0/3d00000.gpu/power/autosuspend_delay_ms=500` (tmpfiles + udev) | E: `18500000.gpu` | Keeps GPU on longer: slight heat |
| GPU devfreq governor/frequency | not present | |
| `MGLRU`, `lru_gen/min_ttl_ms=1000` | E, rebuild (`LRU_GEN` off) | OOM kills sooner under pressure |
| THP `madvise` | A if THP built (not checked) | none |
| `vm.swappiness=35`, `vm.page-cluster=0`, `vm.watermark_scale_factor=200`, `vm.vfs_cache_pressure=75` | A | tuned for 12 GB + zram; without swap, little effect |
| zram: `ZRAM_PERCENTAGE=100`, `MEM_LIMIT_PERCENTAGE=50`, `lz4`; recompression timer (20 min, then 45 min; `type=idle threshold=1024`, `type=huge`, zstd) | E, rebuild (`ZRAM` off); Armbian snippet is distro specific | none; useful for memory, not heat |
| `net.core.default_qdisc=fq`, `tcp_congestion_control=bbr`; `CAKE`, `BT_RFCOMM`, `BT_BNEP` | A if built (not checked) | none |
| `BLK_WBT`, `IOSCHED_BFQ=m`, squashfs, NTFS3/CIFS/NFS/UAS/binderfs | A, rebuild | no I/O scheduler udev rule present |
| `blacklist fastrpc` | Q | |
| 3187.2 MHz OPP DTS patch | Q | never apply |
| CS35L41 patch: poll `IRQ1_RAW_STATUS1`, ignore `PUP_DONE` timeout | same amp as ours; use only if `-110` appears | **Ignores a boost-up failure on speaker amps** |
| `elish-right-slot.sh`: raw `i2ctransfer -f` to amp slot `0x4820` and PLL `0x2c04` every 0.4 s | Q (bus numbers, TDM clock) | **Dangerous**: forced I2C writes; also 2.5 wakeups/s |
| WirePlumber `S16LE/48000` on `alsa_output.platform-sound.*` | E (format depends on our card) | |
| `elish-8bpc.so` LD_PRELOAD rewriting 10-bit formats (GNOME) | Q | |
| `WEBKIT_DMABUF_RENDERER_FORCE_SHM=1` | Q (Adreno fault); only if we see it on Panfrost | |
| Venus VA-API patch, Chrome flags | Q; `--disable-lcd-text`, `--enable-gpu-rasterization` generic | |
| `33c0000.pinctrl` rebind service | Q | |
| Thermal daemon, trip overrides, display refresh, kernel cmdline, power-profiles, TLP rules, touch/input, charge limit, I/O scheduler rule | **not present** | |

Nothing in this repository addresses heat. Its benchmark "power proxy" is idle residency, not watts or temperature.

## 4. Ranked top 5

| # | Problem | Take | Effort | Next step |
|---|---|---|---|---|
| 1 | Heat | Find out MIF/INT rates, then lower MIF | small (read), medium (scaling) | **Read-only first:** `grep . /sys/class/thermal/cooling_device*/{type,cur_state}`; `grep . /sys/class/devfreq/*/{cur_freq,governor}`; `cat /sys/kernel/debug/pm_genpd/pm_genpd_summary` (which domains are on). Then a module that only calls `dvfs.get_rate(acpm, 0, 0..1)` and logs (copy the handle code from `exynos2100-acpm-cpufreq.c`). Then A/B one lower MIF level with temperature logging per artifact 31. **Risk:** too low a MIF can underflow DP or hang (artifact 48 item 2); confirm the ids by reading first (no `ACPM_DVFS_*` numeric definition was found in the files checked; stock's MIF node also says `acpm-ipc-channel = <1>` while our cpufreq uses 0). Artifact 48 already proposed MIF devfreq; the new facts are the 2100 range and the 3172 boot value |
| 2 | Bluetooth | Diagnose, then the pulpoff address service if needed | small | Read-only: `dmesg \| grep -iE 'bluetooth\|hci\|BCM\|10840000'`; `ls -l /sys/class/bluetooth /lib/firmware/brcm/BCM.samsung,p3s.hcd`; `btmgmt info`; `btmgmt config`; `rfkill list`. Failed/absent patch: check the image's initramfs holds the `.hcd` (`hci_bcm` is built in). Unconfigured: set the address from efs |
| 3 | Panel (and heat) | DECON handover KMS with PSR: send frames only on change (DSI connector is already done) | medium | Read-only: `dmesg \| grep 'DECON0 TE trigger'`; `ls /sys/class/drm`. Then extend artifact 52's design with TE-on-change and the frame watchdog from `exynos9820-decon-kms.c`, with 2100 offsets. A one-off experiment (a **write**, needs the lead's approval): set bit 4 of 0x19f00030 with the phone panel unused and log temperature; the phone picture stops updating until the bit is cleared |
| 4 | Audio | DP audio to the monitor over PL330 (no ABOX) | medium | Enable `DMADEVICES`, `PL330_DMA`; add `pdma0` node; port `s10e_dp_audio.c` with DP base 0x10ab0000; run `bist=1` first (link only, no DMA). Speakers via ABOX-without-firmware is the follow-up, **large** |
| 5 | Heat ([A], helps under light load, not at 99 % idle) | Energy model so EAS keeps light work on little cores | small-medium | Add coefficients 89/513/757, enable `ENERGY_MODEL`, make sure the cpufreq module registers the model; check `/sys/kernel/debug/energy_model` |

## 5. Limits
- Recursive tree listings of the kernels are truncated; the inventory comes from commit logs (beyond0lte 36, r8s 100 commits) and single files. "Not there" is limited to that.
- Of the large drivers I read headers or grep hits only; no register-by-register comparison with 2100 except where stated (PDMA request, DP audio FIFO).
- vibeos `docs/` and `patches/` file names were listed (no heat, Bluetooth, sound or Mesa entry by name); their contents and `mobian/docs/` were not read.
- Our running kernel, firmware files on the phone and runtime devfreq state were not checked.
