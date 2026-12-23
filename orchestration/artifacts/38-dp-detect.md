# 38. Monitor detection: "connected" means a DP sink answers on AUX

**Built, not run on hardware.** `p3s_dp.ko` and `p3s_dpkms.ko` for the merged1 kernel (`src/wt-merged`,
`build/v103-merged1-hs`), built on the build host in `~/s21Ultra/dp-detect/` with `W=1`: 0 lines matching
`warning`. Vermagic of both: `7.3.0-p3s-rescue+ SMP preempt mod_unload aarch64`.

| File in `out/extmods-detect/` | sha256 |
|---|---|
| `p3s_dp.ko` | `4f2a32ee246c98db75beefb3276c257be05a5249024b9801d8ef81965556a72b` |
| `p3s_dpkms.ko` | `1c026e909ffb75a70cfa147b71a14349496c533cd0bee07dc2d1896c05d66fc5` |

`SHA256SUMS` and both build logs are in the same directory. **Use the two files as a pair** (the new `p3s_dpkms`
needs `p3s_dp_sink_probe`). Older builds have the same vermagic: check sha256. No kernel change.

## What changed

- `p3s_dp_sink_state()`: same result as before (Type-C only, no hardware). It is now the first condition:
  `altmode 7`, or role host with `ccstat 2` (the replug workaround).
- New `p3s_dp_sink_probe(orient)` (`p3s_dp.c`): the second condition, DPCD 0x000 in 0x10..0x14.
  - AUX not up: the existing `api_aux_up()` bring-up, which reads DPCD 000-00f. AUX up: one 1-byte read.
  - No AUX traffic while DECON2, the stream or BIST is up, or within 5 s of the last probe: cached verdict.
  - 2 failures in a row: disconnected. 6: `restore`, then no probe until the max77705 `irqs` count or the
    orientation changes, or the Type-C condition goes away and comes back.
- `p3s_decon2_detect()` uses both. `restore` on disconnect now happens only when the Type-C condition is false,
  so AUX stays up between probes. The `orient=` fallback also needs the AUX answer.
- `get_edid` and `enable` are unchanged (Type-C gate; they do their own AUX).

Alt mode state: `max77705_typec.c` exports nothing and registers no typec altmode, so it is still read through the
struct copy. No HPD state is readable. In the replug case `altmode_state` stays 0, so AUX alone decides.

## The four cases

| Case | Type-C condition | AUX DPCD_REV | Result |
|---|---|---|---|
| Monitor, alt mode entered | true (`altmode 7`) | answers | connected |
| USB stick | true (host, `ccstat 2`) | no answer (assumed) | disconnected by AUX |
| Hub without monitor | true if host + source or `altmode 7` | no DP in the hub: no answer. DP hub/adapter: **may answer** | disconnected, or possibly connected |
| Replug with role flip | true (host, `ccstat 2`, `altmode 0`) | answers | connected |

## Assumed, not proven

- **Nothing ran on the phone.**
- **Unattended hardware access:** the 10 s poll now sets up clocks, PHY and the SBU/AUX GPIOs by itself, within
  about 10 s of `insmod`, also with a USB stick attached. (Artifact 35 says hardware is first touched by
  `modetest -c`; that is no longer true.) A candidate that fails gets up to 6 full bring-up/restore rounds.
- **A USB device surviving that bring-up** (shared USB/DP PHY). I found no mention of a stage A run with a USB
  device active in artifacts 24 or 26. The old rule would have done the same bring-up through `get_edid`.
- **A DP hub or HDMI adapter with no monitor** may answer DPCD_REV and read as connected. SINK_COUNT
  (DPCD 0x200) would tell; it is not in the plan and not added.
- **A sink that does not answer for about 1 min after plug** (monitor or dock off or slow) stays disconnected
  until a Type-C interrupt or replug. The debugfs typec `retry` does not by itself change `irqs`.
- AUX set up before the firmware finished alt mode entry still works on a later read (without a new bring-up).
- **A monitor in standby** that stops answering AUX reads as disconnected after two polls (once scanout is off),
  and after six it is not probed again, so waking it may not bring it back without a replug.
- A monitor unplugged from a dock **during scanout** is not noticed until scanout stops (Type-C unchanged, no AUX).
- If the max77705 state cannot be read (`orient=` fallback), after giving up only `rmmod` retries.

## On-phone test list (lead)

Preconditions: merged1 booted, watchdog loaded and fed, pstore confirmed, no compositor, old modules removed
(`/root/dp/stage.sh restore; rmmod p3s_dpkms p3s_dp`). Copy both files, check sha256.

```sh
S=/sys/kernel/debug/max77705-typec/state
insmod p3s_dp.ko sbu_sel=0 pn_inv=1
insmod p3s_dpkms.ko backend=decon2
C=$(echo /sys/class/drm/card*-DP-1/status)
# after each step wait 30 s (steps 4 and 5: 90 s, six probes take about 60 s), then:
cat $S; cat $C; dmesg | grep -E 'sink|api|AUX' | tail -20
```

Record `ccstat`, `role`, `altmode`, `irqs` and the status for each.

1. **Nothing attached.** `disconnected`, no `api` lines.
2. **Monitor** (replug after boot). `connected`; `sink connected, orient N` matches `$S`. Watch 1 min: stays
   connected, no repeated `api recon`. `modetest -M p3s-dpkms -c` shows modes; set a mode as in artifact 35,
   leave it 1 min: no `api`/AUX lines during scanout. Quit.
3. **Unplug the monitor** while idle, then repeat once during scanout. `disconnected` within 10 s.
4. **USB stick.** `disconnected`; `api sink probe` 1 to 6, then `giving up`, then silence for 2 min (note if
   `irqs` keeps rising and restarts it). The stick stays enumerated (`lsusb`, `dmesg | grep -i 'usb '`), also
   read a file from it during and after the probes. Phone stays responsive.
5. **Hub without monitor** (plain USB hub, then a DP/HDMI-capable one). Plain: as step 4. DP-capable: record the
   status and `cat /sys/kernel/debug/p3s_dp/status` (`dpcd` line).
6. **Monitor into that hub/dock** after it gave up. Note whether it is detected without replugging the hub.
7. **Replug with role flip.** Replug the monitor until `$S` shows `ccstat 2`, `altmode 0`. `connected`, and a
   mode set works. Try both plug orientations.
8. **Stick, then monitor, fast swaps** (under 10 s). Status must end right within 30 s of the last plug.

9. **Monitor standby.** Set a mode, quit, leave the monitor idle until it sleeps plus 2 min; record status and
   `api sink probe` lines. Wake it, wait 30 s, record again.

Stop and recover: as in artifact 35 ("Stop" / "Recover"): `rmmod p3s_dpkms; rmmod p3s_dp`. **Stop testing and
report** if the stick drops off the bus or the phone stalls.
