# 83. Panel KMS slice 6: panel pipe and takeover

2026-12-23. **Built only. The phone was not contacted.** Plan: `plans/panel-kms.md`, slice 6.
Labels: **V** verified (source, build output, or an earlier p3s reading), **I** inferred, **A** assumed.
Nothing below has run.

## Outputs (`out/extmods-panel-s6/`, `sha256sum -c` passes) (V)
| File | sha256 |
|---|---|
| `p3s_dp.ko` | `fc481e2162b8e7523878d940b2ee5a690f83412080292a909cdeb62d943d7d5c` (identical to merged8a's) |
| `p3s_dpkms.ko` | `815144c4fd67d8c46e0fb2c836bd5088e66b23244c7952fc45d6250a0e1207d0` |
| `build.log` | both modules and checkpatch |

Built on <build-host>: `src/wt-merged8` (`8dbe2c459`, clean), `O=build/v103-merged8a-hs`, `W=1`, 0 compiler and modpost
warnings. Vermagic `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`, `this_module` `0x480`. `modinfo -F alias` is
empty (no autoload). `panel` and `panel_dry` are listed. checkpatch `--strict`: `drv.c`, `panel.c`, `panel.h` 0/0/0;
`backend_decon2.c` keeps its old 4 warnings and 1 check. <build-host> dirs: `s21Ultra/dp-panel-s6/`, `build/ext-panel-s6/`.
Snapshot: `dp/p3s_dpkms.before-slice6/`. Changed: `drv.c`, `Kbuild`; new: `panel.c`, `panel.h`.

## Per plan item
| Item | Done |
|---|---|
| platform driver for `samsung,exynos2100-p3s-display` with `panel=1` | Second `platform_driver`; the `panel=0` driver and fake device are unchanged. No `MODULE_DEVICE_TABLE`. `suppress_bind_attrs`. insmod fails with `-ENODEV` if the probe did |
| 1. domains, clocks, DMA mask | As `simpledrm_device_attach_genpd()`, but any failure fails the probe. `devm_clk_bulk_get_all_enabled`, exactly 6 |
| 2. registers, gate | `devm_ioremap` without claiming. Gate: slice 3's five checks, plus `img_size`, `src_offset`, latched base, no window 2 request pending, `INT_EN` bits 0 and 12, format 0 or 4, TE advancing |
| 3. IRQ | `frame-start` only, `IRQF_NO_AUTOEN`, storm cut-out (50 per jiffy). Frame done is not requested |
| 4. allocate, then remove aperture | Before it: DP backend and scanout buffer, mode config, both planes and CRTCs, `drm_vblank_init(2)`, DP encoder/connector, a test GEM buffer of 18,432,000 B (physical = DMA, below 4 GiB), splash `memremap`, gate again |
| 5. both pipes, register, fbdev | Panel encoder and `DSI` connector after the removal; warns if not named `DSI-1` |
| plane, CRTC, connector | XRGB8888 linear, full screen, source at 0,0; pitch >= 5760, multiple of 4, <= 65532; one mode 1440x3200@60, 71x158 mm |
| flip, event, commit tail | Format, `SRC_SIZE`, `SRC_OFFSET`, `IMG_SIZE`, base, `SHD_REQ BIT(2)`. Event held until request bit clear and `+0x440` = base. `wait_for_flip_done` |
| liveness timer | 50 ms; reports vblank when no interrupt; completes a flip after 100 ms with a warning |
| plane disable, remove | Black splash, found geometry and base `0xfa000000`, wait 100 ms for the latch |
| `panel_dry` | Stops after step 3; DRM not registered |

## Choices made where the plan was open, and deviations
- **Only the panel connector** is made after the removal (plan step 5 puts all pipe setup there): less can fail with a
  dead console.
- **`INT_EN` is never written.** It is `0x3011` as found (V, slice 1); the gate refuses otherwise.
- **Format:** `+0x08` is read, only bits 13:8 replaced by 4 (XRGB8888). Found value `0xff200000`, format 0 (V).
  Scanning with format 4 on this channel has never run (**A**). Slice 3 only wrote base and `SHD_REQ` (V).
- **Panel CRTC starts in `atomic_begin`,** not `atomic_enable`: the standard commit tail updates planes before it enables
  CRTCs, and the DP pipe needs that order.
- **DPMS off** parks the pipe (black, backlight stays on). Backlight and panel sleep are slice 7.
- **After the takeover the clocks and domains are never released** (a second clock enable, domain detach skipped),
  also on rmmod or a failed probe: DECON0 keeps running and DP depends on the same domains. That they stay on after
  rmmod is **I**.
- **`panel=1 fbdev=1` is refused (`-EINVAL`) unless `backend=dummy`.** `panel_dry=1` without `panel=1` is refused.
- **Buffers:** the driver holds a GEM reference until the hardware can no longer read the address (at most the latched
  and the requested one). If the splash does not latch, they stay held.
- No vblank on/off gating of the interrupt: it runs whenever the panel CRTC is on. `vblank=0` affects the DP pipe only.
- `panel=1` no longer means "DMA GEM on the fake device" (slice 5): it needs the display node, so merged7a gives
  `-ENODEV`.

`panel=0` (V by diff, not run): same driver, fake device, probe order and errors. The probe was split into
`p3s_find_ops()` and `p3s_dp_backend_init()`; the log line lost its empty `%s`.

## Every register the panel pipe writes (all through `panel_write()`, V by grep)
| Register | Value | When |
|---|---|---|
| `INT_PEND` `0x19f00070` | `0x1000` | CRTC start; each frame start interrupt |
| `DMA1+0x08` `0x19cb1008` | found value with bits 13:8 = 4 | each flip |
| `DMA1+0x10` | `3200 << 16 \| pitch/4` | each flip |
| `DMA1+0x14` | `0` | each flip |
| `DMA1+0x18` | `0x0c8005a0` | each flip |
| `DMA1+0x40` | buffer address | each flip |
| `SHD_REQ` `0x19f00050` | `0x4` | after each of the above, and each park |
| `DMA1+0x08/10/14/18/40` | the four found values, `0xfa000000` | park: CRTC off (DPMS), plane disable, shutdown, rmmod |

No `TRIG_CON`, `INT_EN`, window, DSC or DSIM write. `panel_dry=1` writes **no** register. `request_irq`/`enable_irq`
make the GIC driver configure and unmask SPI 250. With `backend=decon2`, `p3s_dp` and the DECON2 backend write their
own registers as before.

## Error unwind
| Failure | Result |
|---|---|
| domains, clocks, mask, mapping, gate, IRQ | insmod `-ENODEV` (reason in dmesg); devres releases IRQ, maps, clocks, domains. simpledrm untouched |
| DP backend, mode config, objects, vblank init, test alloc, memremap, second gate | same, plus backend `fini`. simpledrm untouched |
| after the removal (panel encoder/connector, `drm_dev_register`) | backend `fini`, "probe failed after the takeover"; last picture stays, console gone, clocks and domains stay on. **Reboot** |

## Takeover and getting the console back
`aperture_remove_conflicting_devices(0xfa000000, 18432000)` unregisters the `simple-framebuffer` device; its fbdev and
fbcon go with it (V, `aperture.c`). The picture stays until our first flip.
- Failure before that line: nothing changed, console still there.
- After it: **only a reboot restores simpledrm.** `ssh ... reboot`. Nothing persists: the module is not installed for
  autoload. If SSH is dead, the watchdog or the hang-recovery procedure.
- A second `insmod panel=1` after a takeover and rmmod is expected to fail at the domain attach (old genpd devices still
  registered) (**I**). `panel=0` should still load (**I**).

## On-phone test ladder (lead or owner; over SSH; not run)
Preconditions: watchdog armed, pstore working, `journalctl -k -f` open, compositor and display manager stopped, battery
above 50 %, panel awake (`echo 0 > /sys/class/backlight/s6e3had-backlight/bl_power`), kernel merged8a,
`sha256sum -c SHA256SUMS`, `rmmod p3s_panel_probe p3s_dpkms p3s_dp` (ignore "not loaded"). Load `p3s_dp.ko` with
today's parameters (needed even with `backend=dummy`).

### 1. First test: dry run. The picture never changes, also on unload
`insmod p3s_dpkms.ko panel=1 panel_dry=1`
| Check | Expected | Stop if |
|---|---|---|
| dmesg | `panel gate PASS, dma1_in_ctrl_0 0xff200000`, `panel_dry: clocks and domains held` | `GATE FAIL`, insmod error, hang |
| `/sys/kernel/debug/pm_genpd/pm_genpd_summary` | `pd_dpub`, `pd_dpuf0`, `pd_dpuf1` on, with a consumer for `19f00000.display` beside simpledrm's | a domain without our consumer |
| `/sys/kernel/debug/clk/clk_summary` | the six DPUB/DPUF0 gates enabled, count one higher than before | not enabled |
| `grep p3s-panel /proc/interrupts` | present, count 0 | count not 0 |
| `rmmod p3s_dpkms` | console unchanged and still updates (`echo test > /dev/tty1`), brightness works | oops, black, hang |

Do not go on unless all of this holds. Then `rmmod` and load once more: must work again.

### 2. Takeover with the console
Optional guard: `systemd-run --on-active=600 systemctl reboot`.
`insmod p3s_dpkms.ko panel=1 fbdev=1 backend=dummy`
| Check | Expected | Stop if |
|---|---|---|
| dmesg | `removing simpledrm`, `panel and dummy backend ... DMA GEM`, no `panel connector is` warning | black panel, `flip_done timed out`, storm, `FIFO` errors, `not latched` |
| panel | console. With the dummy DP connector also present it will probably use only the top 1440x1080 (**I**) | wrong colours, skew, wrap |
| `modetest -M p3s-dpkms -c` | `DSI-1` 1440x3200 and `DP-1` (dummy) | `DSI-2` |
| `modetest -M p3s-dpkms -s <dsi>:1440x3200` | correct pattern, red is red | swapped colours, garbage |
| same with `-v` | about 60 flips/s, no tearing, no warnings | flips at about 10/s (timer path: interrupt or latch broken) |
| `grep p3s-panel /proc/interrupts` twice, 5 s apart | about 300 more | 0 or far more |
| idle 10 min, brightness sweep | no DCS errors | errors |
| `grep Cma /proc/meminfo` across repeated `modetest` runs | returns to the same value | keeps falling (buffer leak) |
| `rmmod p3s_dpkms` | `panel: parking, latched base 0x........ in_ctrl_0 0x........` (not the splash: format field 4, `0x...04..`), `splash latched`, **black** panel, no hang | `splash not latched`, hang |
| `pm_genpd_summary` | the three domains still on | off |
| `reboot` | console back | |

### 3. After a reboot: both outputs
`insmod p3s_dpkms.ko panel=1 backend=decon2` (no `fbdev`). The panel keeps its last console picture until a client
draws. Both connectors, then both patterns at once (`modetest -s <dsi>:1440x3200 -s <dp>:1920x1080-60 -v`). Stop: any
of the above, a DP regression, `vblank wait timed out`.

Then reboot and repeat test A of artifact 79 with `panel=0` as the regression check.

Global stop: two hangs in this slice; S2MPU/SysMMU fault or DPU `DEADLOCK`; panel output a reboot does not repair.

## Not done
- DPMS/backlight and parking before panel sleep (slice 7). Blanking with `bl_power` while active relies on the timer.
- No PM ops: **do not suspend** with `panel=1`. `patches/suspend/p3s_dpkms-pm.diff` was not ported.
- Vblank interrupt gating, zero-copy DP (slice 9), units and userspace (slice 8).
- No debugfs register read-back: after the takeover the probe module refuses to read, so the park log line is the only
  view of the latched registers.
- No review by a second person, no `dtbs_check`, no test of the `CONFIG_DRM_GEM_DMA_HELPER=n` build.
