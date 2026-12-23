# 24. DP out, stage A (AUX: DPCD and EDID)

Date: 2026-12-23 (phone clock reads 2026-12-22 UTC). **DPCD and EDID have not been read.** The module is built but has never been loaded.

## State
- Phone hung at about 17:40 UTC on 2026-12-22 during read-only recon and stopped answering on Wi-Fi.
- Cause (inferred, not proven: no pstore or dmesg was captured): my command, not a module. `grep` over `/sys/kernel/debug/regmap/dummy-system-controller@0x0000000015860000/registers` reads every PMU register in the 64 KiB window; some of them evidently stall the bus or are firewalled. **Never dump that regmap file.** Read single PMU words through `regmap_read`.
- The command ran past 120 s, then ssh reported `Connection to 192.0.2.187 closed by remote host`. Later connections timed out for over 10 minutes. Counted as crash 1 of 3. No pstore was read.
- **Stopped by the orchestrator's order:** it reports the phone is back up and that there is to be no ssh, no `insmod` and no stage. Stage A will run later with the owner at the phone and a watchdog kernel. My earlier background wait loop (`ssh ... true` only) got an answer at 04:58:45 AEDT, about 18 minutes after the hang; nothing was read. I ran nothing on the phone after the order. How it came back is unknown to me.
- A Samsung device in MTP mode (`04e8:6860`) is on the laptop's USB. Not identified and not touched.

## Recon (before the hang)
| Item | Result |
|---|---|
| Kernel | `7.3.0-p3s-rescue+ ... #1 SMP PREEMPT @1797529990`, built-in HS DTB |
| cmdline | no `clk_ignore_unused` / `pd_ignore_unused` |
| Type-C (17:35 UTC) | `ccstat 1 (sink)`, `altmode 7`, `dp_modes 00000405`, `role 1` (host), `orient 2` (reverse, CC2); log: partner `04e8:a020`, pin C |
| Touch | both ILITEK by-id nodes present |
| Temperatures | 73 to 74 C |
| Power domains | `power-domain@15862480` (hsi0), `@15862000` (dpub), `@15862080`, `@15862100` all on |
| iomem | `10ae0000-10ae27ff` pma, `10af0000-10af07ff` pcs, `10c00000-10c001ff` phy, all claimed by `10c00000.phy`; DP link `0x10ab0000` unclaimed |
| Clocks | `gout_hsi0_usb31drd_aclk_phyctrl`, `_usbpcs_apb_clk`, `_usbdpphy_scl_apb`: enable count 0, hardware off. Our clk driver has no DP_LINK gates |
| GPIO | gpp13-3 (aux OE, active low): input, pull-down, reads 1. gpp12-0 (SBU select): input, reads 0. gpm17-0 (usb dir): input, pull-up, reads 1 (may be undriven). All unclaimed |
| Regulators | the PHY's `vdd*-usbdp` and `pll` supplies have no voltage information in our DT (no real rail is bound); nothing was changed |
| Other | a `ninja` (Mesa) build was running |

No DP or PHY register was read before the hang. `/root/dp/` does not exist yet.

## Open points for the runner
- All three USBDP supplies sit on `regulator-dummy`. Which real rails feed the PHY, and whether they are on, is not established. If the PLL does not lock or AUX is silent, check this before the RX tune table.
- `link` only checks that `gates` ran. Confirm CMU_HSI0 `0x2008` reads back with bit 21 set before running `link`.
- After a replug or role change mid-session: run `restore`, re-read `orient`, start over.
- `stage.sh` does not start the `dmesg -w` capture, and its journal holds command names, not writes.

## DP lanes with the `-hs` DTB
`phys` holds only the UTMI (USB2) PHY, so the PIPE3 instance of `phy-exynos5-usbdrd` is never initialised. The combo PMA is therefore unused by USB and all four lanes are free for DP (pin C). It also means nobody has taken the PMA out of reset or isolation (PMU `0x730`, not yet read): the module has to do both, and any PMA access before that hangs the bus (t2s experience).

## Module `dp/p3s_dp/`
One debugfs command per step (`/sys/kernel/debug/p3s_dp/cmd`), every write logged, undo stack replayed by `restore` and on unload. Loading it touches no register.

| Command | Writes | Prerequisite |
|---|---|---|
| `recon` | none (PMU 0x72c/0x730, CMU_HSI0 DP gate and QCH words, GPIO levels) | |
| `clk` | enables the four PHY clocks through the clk framework | |
| `gates` | CMU_HSI0 `0x2008`, `0x2004` manual on; QCH `0x3018`, `0x3014` as the in-tree `exynos2100_enable_qch` | |
| `link` | none (DP `SYSTEM_*` and AUX registers; VERSION is the canary) | `gates` |
| `iso` | PMU `0x730` bit 0 | `clk` |
| `apb` | combo `SECPMACTL` (0x48) only | `iso` |
| `canary` | none (PMA words) | `apb` |
| `phy` | vendor `phy_init_setting` + `mode_setting` for pin C, release PMA and DP resets | `canary`, `link` |
| `aux` | DP sysclk = osc, SW reset, PCS/AUX function enables | `link` |
| `gpio` | gpp12-0 = `sbu_sel`, gpp13-3 low | |
| `dpcd`, `sweep`, `edid` | AUX transactions | `phy`, `aux`, `gpio` |

Differences from t2s:
- Vendor `ctrl_pma_ready` is used without `CLKRST_LINK_PCLK_SEL` and without clearing `LINKCTRL_FORCE_PIPE_EN`: both move the pipe clock of the running xHCI.
- Lane mux and enable are `0xf` (vendor pin C), not t2s's pin D `0xc`/`0x3`.
- `sbu_sel` and `pn_inv` are independent parameters; `sweep` tries all four.
- EDID alignment and validity come from header and checksum, not a fixed one-byte shift.
- The USB-SS RX tune table (`default_sfr_update`) is left out. If AUX stays silent, it is the first thing to add.
- Orientation and pin assignment are module parameters (`orient=2 pins=C`). The in-kernel hook (Type-C mux / `drm_dp` HPD from DP Status bit 7) is later work.

## Paths
- Source (laptop): `/home/<user>/Documents/s21Ultra/dp/p3s_dp/` (`p3s_dp.c`, `Kbuild`, `Makefile`, `stage.sh`)
- Module (laptop): `/home/<user>/Documents/s21Ultra/dp/p3s_dp/p3s_dp.ko`, log `build.log`
- Container: `/home/<user>/s21Ultra/dp/p3s_dp/` on `<user>@<build-host>`
- `stage.sh` has not been run.

## Not in this report
No register dumps (none were taken before the hang), no stage dmesg, no DPCD or EDID. Link training and video were not worked out further; see artifacts 12 and 21 and t2s `docs/DP_OUT.md` (M3 map: DECON2/DPP2 path, physical rather than IOVA framebuffer address).

## Build
<build-host>, `build/v103-extdisp-rescue-hs` (not rewritten), `W=1`: exit 0, 0 warnings or errors. vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`. `p3s_dp.ko` sha256 `457b765a22e8f5cc43e57260c95f19fa5808fd76c59c1a98ed0d3689f586ec84`.

The banner timestamp is the same in all the extdisp builds, so it does not tell them apart. **Before insmod, diff the phone's `/proc/config.gz` against that build's `.config`** (artifact 20 says struct layouts differ between builds with the same release string).

## Next steps (later, with the owner at the phone and a watchdog kernel)
1. Save `/sys/fs/pstore/*` (check mtimes; `pmsg-ramoops-0` carries the console).
2. `modprobe exynos2100-acpm-cpufreq; echo 2 > /sys/module/max77705_typec/parameters/dp_altmode`, then a human replug of the monitor. Require `altmode 7` in the state file.
3. Config diff, copy `p3s_dp.ko` and `stage.sh` to `/root/dp/`, start `dmesg -w` to a file on the phone and on the laptop.
4. `insmod /root/dp/p3s_dp.ko orient=<from state>`, then `stage.sh` with `recon`, `clk`, `gates`, `link`, `iso`, `apb`, `canary`, `aux`, `phy`, `gpio`, `dpcd` (else `sweep`), `edid`. Check after each one. Treat a bus hang as possibly needing a human power cycle. A new watchdog kernel means a new build directory: rebuild the module against it and repeat the config and vermagic checks.
