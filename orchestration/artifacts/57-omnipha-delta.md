# 57. What omnipha has that we do not (surveyed 2026-12-23)

Read-only survey through the GitHub API. No clone, no phone contact.
Labels: **[V]** verified in the linked page, file or command. **[I]** inferred. **[A]** assumed.
omnipha's hardware results are reported by its own agents: a [V] link proves the code or the claim exists, not that the feature works.

`R` = https://github.com/omnipha/linux-samsung-s21-exynos2100

## Bottom line

- Only one thing on our missing list has p3s code we lack: **the modem (LTE data)**, on branch `feat/cp-ipc-252`.
- The S10+ repo has MAX77705 charger fixes that apply to a bug we have (section 4a).
- GPU devfreq is **not** missing: it is already in our base (section 2).
- Suspend has a partial branch (`fix/suspend-148`).
- The p3s repo has **nothing new** for panel KMS, DisplayPort, thermal, PCA9468, audio, cameras, fingerprint or haptics. [V: full commit and file lists of `main` and both unmerged branches]

## Our base

- Base: omnipha `4e96a5b7b` ("v103") + unboundsrv 0001-0003 + 13 commits of ours (review fixes, cpufreq module, idle states and PMU handshake, typec/PD/water, CMA). [V `git -C src/wt-water log --oneline 4e96a5b7b..HEAD`]
- "Ours" below = `typec-water` `07f5db54a` (the `merged5` build, [artifact 43](43-typec-water.md)). Artifact 56 changes only modules. Which image the phone runs now was **not** checked. [A]
- Our initramfs already has `b35408fd2` (`packaging/b35408fd2-init.patch`, [artifact 10](10-packaging.md)). [V]

## 1. Repositories of omnipha

Source: `gh repo list omnipha --limit 100`, 28 repositories. [V] Userspace or tooling for phones is marked **U**.

| Repository | What it is | Last push | For us |
|---|---|---|---|
| linux-samsung-s21-exynos2100 | p3s kernel + `p3s-rescue/` scripts, initramfs, rootfs recipe (Debian) | 12-21 | **U**, our base |
| linux-samsung-s10-exynos9820 | S10/S10+ kernel 7.3.8 with drivers and Debian userspace files | 12-22 | **U**, reference drivers |
| linux-samsung-s20-note20-exynos990 | Exynos 990 kernel (fork) | 12-20 | no KMS driver found |
| linux-samsung-s10-exynos9820-fork-chiffathefox | older S10 tree, 7.2-rc2 | 11-14 | superseded |
| linux-google-gs101 | Pixel 6 kernel snapshot | 12-22 | covered in artifact 50 |
| linux-qualcomm-sm8250 | SM8250 kernel (OnePlus 8 Pro) | 12-23 | no |
| linux-qualcomm-sm8350 | SM8350 kernel 7.3.8 | 12-22 | no |
| linux-qualcomm-sm8450 | SM8450 kernel 7.3 | 12-21 | no |
| linux-qualcomm-sm7635 | SM7635 kernel 7.3 (fork of torvalds/linux) | 12-20 | no |
| linux-mediatek-mt6855 | MT6855 kernel 7.3.8 | 12-22 | no |
| linux-sm7635 | SM7635 vendor-based 6.1 tree | 11-07 | no |
| linux-sdm670 | SDM670 kernel mirror | 10-19 | no |
| linux-sm61x5 | SM6125 kernel mirror | 10-18 | no |
| linux-sm8250-legacy | old OnePlus 8 Pro patch records | 11-15 | no |
| ports | device database and packaging; `devices/samsung-p3s/` holds only `device.yaml` (**U**, nothing for p3s) | 12-21 | see column 2 |
| images | image definitions, marked obsolete (**U**, no p3s file matched) | 12-14 | see column 2 |
| builder | pmbootstrap fork (**U**, no p3s file matched) | 12-10 | see column 2 |
| recipes | appliance recipes (**U**, no p3s file matched) | 12-08 | see column 2 |
| deck | Phosh fork, mobile shell (**U**, not needed with niri) | 12-21 | see column 2 |
| keel | Phoc fork, compositor (**U**, not needed) | 12-20 | see column 2 |
| rudder | Stevia fork, on-screen keyboard (**U**) | 12-15 | see column 2 |
| pmaports-mirror | read-only upstream pmaports mirror (**U**) | 10-18 | see column 2 |
| device-realme-rmx3301 | device tracker | 12-08 | no |
| device-nothing-asteroids | device tracker | 12-08 | no |
| device-xiaomi-laurel | device tracker | 12-08 | no |
| device-oneplus-instantnoodlep | device tracker | 11-04 | no |
| market | used-price estimates | 12-15 | no |
| .github | org profile and workflows | 12-20 | no |

No Mesa fork, ALSA UCM or firmware extraction tool for p3s appears in that list. [V for the repo names]

## 2. Kernel repo: branches, tags, releases, commits after our base

- 0 tags, 0 releases, 0 forks, no wiki (`git ls-remote` on `.wiki.git`: not found). [V]
- `main` = `c3f0fc2bf`, 9 commits ahead of `4e96a5b7b` ([compare](https://github.com/omnipha/linux-samsung-s21-exynos2100/compare/4e96a5b7b...main)). [V]
- Unmerged: only `feat/cp-ipc-252` (41 ahead of main, [compare](https://github.com/omnipha/linux-samsung-s21-exynos2100/compare/main...feat/cp-ipc-252)) and `fix/suspend-148` (3 ahead, 116 behind, [compare](https://github.com/omnipha/linux-samsung-s21-exynos2100/compare/main...fix/suspend-148)). All other 21 branches are 0 ahead. [V]
- `fix/poweroff-s2mps23-244` is 0 ahead: it is already in our base. Artifact 50 calls it unmerged, which is stale. [V]

The 9 commits on `main`: the two cpboot commits below; the rest are docs, a test/CI change and merges. [V]

### Modem (and CP-related PMU / regulator / DT)

| Commit(s) | Adds | Status for us |
|---|---|---|
| [`4863a772b`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/4863a772b), [`86a3fd973`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/86a3fd973) (main, merged `c3f0fc2bf`) | `exynos-cpboot` driver for S5123AP, `cp_mailbox` + `modem@14020000` DT nodes, `CONFIG_EXYNOS_CPBOOT=y`. Inert until userspace powers the CP | we lack this |
| [`46593c227`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/46593c227) .. [`ecaf17bf2`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/ecaf17bf2) | CP handshake, crash log, `sys_rev` sysfs, ECT region, many RF investigation docs | we lack this |
| [`6001edc48`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/6001edc48) | s2mps24 `buck7s` (`vdd_lldo1s`, 1.1 V) always-on; author's root cause for the RF failure ([#252](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/252)) | we lack this |
| [`ae9119a40`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/ae9119a40) | PKTPROC v2 downlink ring (`rmnet0`) | we lack this |
| [`d9e2df291`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/d9e2df291) .. [`0f1689e8f`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/0f1689e8f) | `p3s-rescue/scripts/p3s-modemd` (Python, about 3000 lines), `p3s-modem.service`, ModemManager D-Bus stand-in, IPv4v6, renewal fixes | we lack this |

Author's claim on the branch STATUS: LTE and GSM data work, IPv4 and IPv6, Wi-Fi-off reboot passes; 5G not tested. No voice calls or SMS are claimed. [V claim, [#253](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/253)]

Checks of fit:
- `drivers/` and `arch/` hunks of `main` and `cp-ipc-252` apply cleanly to `typec-water` except `p3s_rescue_defconfig` (our edits at the end of the file; add the lines by hand, and in the <build-host> build script, where artifact 36 says our config options live). [V `git apply --check`; not built, not booted]
- PMU: cpboot uses the `samsung,pmu-syscon` regmap (registers `SYSTEM_OUT`, `CP_OUT`, `CP_CONFIG`, `CP_INT_EN`); our idle handshake in `drivers/soc/samsung/exynos-pmu.c` uses its own `of_iomap` and `CPU_INFORM`/interrupt-generator registers. No shared register seen. [I]
- Daemon safety: `radio` is opened `"rb"`; EFS files are read with `debugfs -R cat` (no `-w`); the NV working copy is `nv_run.bin` in the runtime dir, default `/run/p3s-modem`. `r+b` opens are on `/dev/cp_rmem*` (shared RAM). [V grep of the daemon; not a full audit]
- Needs on Arch: Python 3, `debugfs` (e2fsprogs), NetworkManager for the `p3s-gsm` profile. It conflicts with real `ModemManager.service` (it takes its D-Bus name). [V unit file]; Arch behaviour untested. [A]
- `p3s-modemd` defaults to `sys_rev=0x16`, tuned on their unit. Check ours before powering the radio. [V default; effect on another board revision I]

### Bluetooth / Wi-Fi

| Commit | Adds | Status |
|---|---|---|
| [`e09fe6160`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/e09fe6160) ([#257](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/257)) | `mac80211` + `mt76x2u` for an external MT7612U USB Wi-Fi stick | we lack this (only useful with that stick) |

Nothing new for the internal BCM4389 or Bluetooth. `CONFIG_BT=y` is already in our build. omnipha reports `hci0` up and scanning; pairing and A2DP unmeasured. [V claim]

### Suspend ([`c538e038c`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/c538e038c), [`2e219561b`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/2e219561b), [`7b0e234ba`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/7b0e234ba))

- Adds PMIC IRQ domain, RTC alarm wake, power key changes, `PM_DEBUG`, probe script, and [a suspend audit](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/fix/suspend-148/p3s-rescue/docs/p3s-suspend-148.md). Their verdict: `PARTIAL`. [V claim]
- Status: we lack this. The regulator and RTC hunks **do not apply**: the branch predates the upstream #244 power-off changes that are in our base. DT and key-driver hunks apply. [V]
- The audit lists what else blocks real suspend: USB does not survive it, clock drivers have no suspend registers, `samsung,exynos2100-pmu` did not bind. [V doc]

### Initramfs

[`b35408fd2`](https://github.com/omnipha/linux-samsung-s21-exynos2100/commit/b35408fd2) (load UFS even in USB host role; the author's diagnosis of the #255 hang): we already have equivalent (`packaging/b35408fd2-init.patch`). [V]

### Other subsystems: nothing after our base

Display (DECON/DSIM/s6e3had/DP), thermal, cpufreq/devfreq, cpuidle, charger/fuel gauge/USB-C, audio, sensors/haptics/fingerprint: no commit on `main` or the two branches. [V file lists]

Already in the base, worth knowing:
- GPU devfreq exists: `gpu_opp_table` 82.875-130 MHz, GPU `cooling-maps` in `exynos2100-p3s.dts`, `DEVFREQ_THERMAL=y`, `PM_DEVFREQ=y` in `build/v103-extdisp/.config`. So the gap is higher OPPs, not devfreq itself. Not checked on our phone. [V files; runtime A]
- `exynos_dsim_bl`, TSL2510 light sensor, CS35L41 probe and the card skeleton are also in the base. [V/I]

## 3. README, status, issues

[STATUS.md](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/Documentation/p3s/STATUS.md) (branch version is newer). All [V claim]:

- Works: boot, UFS, USB gadget and SSH, fuel gauge/charger (attached), power key, backlight, touch, Wi-Fi, light sensor; Bluetooth scan.
- Partial: display (`simpledrm` only), GPU (opt-in), thermal (4 zones, 40-50 C in their measurements, without CPU cooling), RTC; modem on the branch.
- Not working: suspend ("deferred by owner"), speakers/mics, IMU/compass/barometer/proximity (behind BCM4773).
- Not measured: haptics (`cs40l25a`), fingerprint (QBT2608), GPS, NFC, cameras, volume keys press.
- No roadmap found (README grep and no wiki). [V]

Their 40-50 C is not comparable with our 73 C (different kernel, no external monitor stated). [I]

Audio: [the ABOX audit](https://github.com/omnipha/linux-samsung-s21-exynos2100/blob/main/docs/p3s-abox-audio-audit.md) reports that EL2 refuses the AUD S2MPU permission call (`0x702`) and the Calliope firmware is signed. Read it before any audio work. Internal speakers stay blocked there; USB-C audio and BT A2DP are their fallback. [V claim]

Issues worth reading (no open PRs; all PRs are closed; 0 forks) [V]:
- [#225](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/225) open: panel shows static after wake (simpledrm + `exynos_dsim_bl`, which we share).
- [#252](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/252), [#253](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/253), [#256](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/256) open: modem.
- [#255](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/255) open: boot hang; the author blames the UFS gate (we carry that fix). Artifact 06 notes a second early hang in that build was not ruled out.
- [#205](https://github.com/omnipha/linux-samsung-s21-exynos2100/issues/205) closed: native display documented as a limit.

## 4. Ranked: what to pull

Ranked by: on our missing list, run on a p3s, stays off the boot path. Only items 1 and 3 are p3s code. Items 2, 4 and 5 come from the S10+ (same MAX77705 chip for 2 and 4; 9820 SoC for 5).

| # | What | Files / range | Effort | Risk to boot | Replaces / conflicts |
|---|---|---|---|---|---|
| 1a | Modem driver only | `4863a772b`, `86a3fd973` | small | low-medium: built in, adds DT nodes and IRQs; author calls it boot-inert [V claim] | replaces nothing; defconfig by hand |
| 1b | Working LTE data | rest of `main..feat/cp-ipc-252`: `exynos-cpboot.c`, p3s DTS (`buck7s`, ECT), `p3s-modemd`, service | medium | medium: a regulator forced on, a transmitting radio, little soak; we boot with `softlockup_panic=1`, so a driver hang reboots. One hang on this branch (#255) was in a modem-work image; its cause is the UFS gate we already fixed | adds userspace daemon; conflicts with ModemManager |
| 2 | **MAX77705 charger fixes**: apply the battery CC limit at probe, fix the limit encoding ([`65c7db5cb`](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/65c7db5cb)); prequal/OVP health fix ([`861096d2a`](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/861096d2a)). See 4a | `drivers/power/supply/max77705_charger.c` | small (hand port, our file has diverged) | low to boot; a wrong current value is a battery risk | merges with our charger changes |
| 3 | RTC alarm wake and PMIC IRQ (first step to suspend) | `c538e038c..7b0e234ba`: `s2mps23_acpm_key.c`, `rtc-s2mps23-acpm.c`, regulator, DTS | medium (manual rebase) | medium-high: touches PMIC regulator code that also does power-off | conflicts with upstream #244 code in our base, not with our patches |
| 4 | **Automatic USB-PD sink** from DT `sink-pdos` (5-9 V): [`max77705-typec.c`](https://github.com/omnipha/linux-samsung-s10-exynos9820/blob/main/drivers/usb/typec/max77705-typec.c), [notes](https://github.com/omnipha/linux-samsung-s10-exynos9820/blob/main/Documentation/beyond2lte/typec-pd-204.md) (9 V measured on S10+) | take the PDO negotiation only; its file has no DisplayPort alt mode or moisture handling in a grep | medium | medium: changes input voltage | would replace our debugfs PD request (`pd-request`); must keep our `max77705_typec.c` DP and water code |
| 5 | Panel KMS reference: [`exynos9820-decon.c`](https://github.com/omnipha/linux-samsung-s10-exynos9820/blob/main/drivers/gpu/drm/tiny/exynos9820-decon.c), [notes](https://github.com/omnipha/linux-samsung-s10-exynos9820/blob/main/Documentation/beyond2lte/display-decon-15.md) | read only | small to read; port is large | none to read | Artifacts 50/51 already use pulpoff's 9820 DECON driver. omnipha's adds: backlight under the connector, panel sleep-in/out in disable/enable, system sleep hooks, `disable=1` fallback. A grep found no `drm_vblank_init`/`handle_vblank`, so it is no vblank reference |

### 4a. The charger bug is in our driver

In `typec-water`, `max77705_set_property()` clamps `CONSTANT_CHARGE_CURRENT` to `MAX77705_CURRENT_CHGIN_MAX` (3200000) and divides by 50000, giving 64 for a 6-bit field. [V `max77705_charger.c:469-473`, `:149-157`; `max77705_charger.h:132-134`] So a sysfs write above 3150 mA wraps to the lowest code. [I from the field width; omnipha states the same]
Probe never writes `CHG_CC_LIM`, and `p3s_battery` has no `constant-charge-current-max-microamp`, so the charge current is whatever the bootloader left. [V grep of the driver and p3s DTS]
The input-current `-1` encoding fix is already in our file. [V `:171-172`]
Do **not** copy the S10+ value (2.85 A); take the p3s limit from the stock DT. [A: not looked up]

### Also available, lower value

- Sensor hub bridge: [BCM4775x SSP to IIO](https://github.com/omnipha/linux-samsung-s10-exynos9820/blob/main/Documentation/beyond2lte/sensors-ssp-iio-8.md). Large; needs vendor `lhd` userspace and a firmware patch blob; portability to p3s [I].
- MT7612U USB Wi-Fi (`e09fe6160`): small, only with that stick.
- Not useful for audio: the S10+ ABOX driver is 9820-specific and their loudspeaker row says audible playback is still open. [V claim / I]

## Not checked

- Nothing was built or booted. `git apply --check` covers only `arch/` and `drivers/`.
- `p3s-modemd` and `exynos-cpboot.c` were searched, not reviewed line by line.
- Sibling repos: file trees were truncated by the API; only selected directories and docs were read. "Absent" there is not proof.
- Issue comments were sampled, not all read.
