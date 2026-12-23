# 39. DP alt mode after a replug that leaves the phone as power source (`typec-replug`, merged3)

**Nothing here was run on the phone.** No ssh, adb or flashing. Compiled only.

## Root cause (in the driver)

`src/wt-pd/drivers/usb/typec/max77705_typec.c` at `8c5e245a6`. Discovery was gated on **power** role (`ccstat == CC_SINK`),
not on data role, in all three places that can start it:

| Line | Code | Effect as source (`ccstat 2`) |
|---|---|---|
| 529-536 (`apply`) | `if (role == USB_ROLE_HOST && d->ccstat == CC_SINK)` ... `else d->altmode_state = 0;` | work never scheduled; state forced to 0 |
| 281-283 (`altmode_work`) | `if (d->role != USB_ROLE_HOST \|\| d->ccstat != CC_SINK \|\| ...) return;` | a queued run returns |
| 643-644 (`retry_write`) | same test, `ret = -ENODEV` | manual retry refused |

As source the phone is still data host: lines 490-493 give `USB_ROLE_HOST` from `PD_DATAROLE_DFP` with a PD contract,
or from `source` without one. The sink-only gate was deliberate: the comment above `dp_altmode` (wt-pd line 255) says
discovery is done by the driver for "data host but power sink" because the firmware does not run it there.

Also found: a failed step left `altmode_state` nonzero with nothing to try again, and the work wrote the state without a
lock, so an unplug during a run could leave a stale value that blocked the next attach (artifact 33, "Open").

### Evidence that this may not be the whole reason for the blank screen
The frozen build-host copy `dp-merged2/p3s_dp/p3s_dp.c:2638-2644` (`typec_read`) and artifact 38 say that as source +
data host **the MAX77705 firmware enters DP alt mode itself** ("measured: AUX answers, link trains") and the driver
state stays 0. If so, the skip in the driver was harmless there, and a blank monitor has another cause (display modules,
or a replug where the firmware did not enter the mode). Not resolved here. The new module parameter allows an A/B test.

## Change
Branch `typec-replug` from `pd-request`, worktree `src/wt-replug` (laptop and build host). **Not committed** in either
place; the one changed file is identical on both (sha256 `5cf23d14...4d130`).

- Alt mode runs when data host and `ccstat` is sink or source.
- New parameter `dp_altmode_source` (default Y, writable at run time). `N` restores the old sink-only gate.
- An unanswered or refused step is retried 3 times, 1 s after the failure (each retry restarts at Discover Identity).
  An ACK without a DisplayPort SVID or mode is final. DP Configure is retried in place (mode already entered).
  After the last Configure failure the state is still 7, as before.
- Each attach has a generation number: a run from an earlier attach cannot write the state or requeue itself.
- `retry` (debugfs) accepts source too and resets the retry count.
- New struct fields are after `pd_raised`, so the layout `p3s_dp` copies is unchanged; `altmode_state` stays 0..7.
- No change to VBUS, charger, PD request or role code.

**Power-role / data-role swap: not done.** I found no swap opcode in `dp/ref/` or the artifacts (only a note that the
firmware sends and handles `DR_SWAP` itself, `dp/ref/t2s/DP_OUT.md:235`). If the phone ends up as data **device**
(`role` 2, `dfp=0` with a contract), this change does nothing and the monitor stays blank until a replug.

## Outputs
| File | sha256 |
|---|---|
| `out/boot-v103-merged3-hs.img` | `e95aaaaae492740f82fe719ec80fc52e5b57754bda1bec335a427a9178e64273` |
| `out/modules-v103-merged3.tar.xz` (22 modules) | `b7cafc47ff3c8061e68528c034c6d4637a6fc595d0d8994b103057a5013c3e77` |
| `out/extmods-merged3/p3s_dp.ko` (not in SHA256SUMS) | `4613daddf71eb6cd3d63cd4813efd8ee8e35b0128067dafb98a6c22feaccc159` |
| `out/extmods-merged3/p3s_dpkms.ko` (not in SHA256SUMS) | `e823304e031168cd624ca1668874c0cf95c531c61a316de49e70f34ea67254ff` |

The display modules are byte-identical to merged2's. They were built from copies of the sources in the build host's
`dp-merged2/` (laptop `dp/` had changed), in `dp-merged3/`.

Build: build host `build/v103-merged3-hs/build-merged.sh -hs exynos2100-p3s-hs` (merged2 script, only source dir and
names changed). Checks: `BUILD_OK`, `EMBED_OK`, `KO_UNCHANGED`, all four config checks, 0 `warning` lines (kernel and
display modules); `checkpatch.pl` clean on the diff; `dp_altmode_source` in `System.map`, "altmode: retry" in `Image`;
Image and tarball sha256 equal to the build host; `avbtool verify_image` pass (as `boot.img`), `unpack_bootimg` payloads `cmp` equal, size 67108864; module file list
same as merged2; `sha256sum -c SHA256SUMS` all OK. The driver itself was not built with `W=1` or sparse.

## Unproven
- That this fixes the blank monitor (see the evidence above).
- What the firmware does with our VDMs while source, especially if it has already entered the mode: Enter Mode may be
  refused (then 4 attempts, `altmode 4`), or DP Status/Configure may disturb a working link. We choose pin D over C.
- VDMs as source before a PD contract exists. A plain USB device (stick) is also data host: it now gets up to 4
  unanswered Discover Identity attempts (about 1 s each, the driver lock held during each) and, if a disturbance is
  seen, `dp_altmode_source=N` turns this off.
- The VDM helper (unchanged) does not clear the previous reply, so a retry could accept a stale one.
- An unplug and replug that both happen inside one blocked interrupt (under about 1 s) is still seen as one attach.
- Retry and generation logic have never executed.

## On-phone test list (lead)
0. Rollback pair ready: `out/boot-v103-merged2-hs.img` and `out/modules-v103-merged2.tar.xz`. Flash as artifact 36
   describes with the merged3 files and `out/extmods-merged3/`. merged3 includes everything untested in merged2.
1. `S=/sys/kernel/debug/max77705-typec/state; P=/sys/module/max77705_typec/parameters`
   `cat $P/dp_altmode $P/dp_altmode_source` (expect `2`, `Y`).
2. Plug the monitor until `$S` shows `ccstat 1`. Expect `altmode 7` as before, no `altmode: retry` lines.
3. **Baseline for the source case, old behaviour:** `echo N > $P/dp_altmode_source`, replug until `ccstat 2`.
   Wait 30 s. Record `cat $S`, `dmesg | grep -E 'altmode:|max77705' | tail -20`, whether the picture appears, and
   `cat /sys/class/drm/card*-DP-1/status` (display modules loaded).
4. **New behaviour:** `echo Y > $P/dp_altmode_source`, replug until `ccstat 2`. Record the same. Wanted: picture,
   `altmode 7`. Repeat 5 times, both plug orientations. Report `role`, `dfp`, `psrdy` for each.
5. If 3 gives a picture and 4 does not, the driver's VDMs are harmful: leave `N` (or
   `max77705_typec.dp_altmode_source=0` in `CONFIG_CMDLINE`) and report.
6. **Retry, deterministic:** USB stick as source (`ccstat 2`). Expect `retry 1 of 3` to `retry 3 of 3`, then silence;
   the stick enumerates and stays usable (`lsusb`, read a file). `echo 1 > /sys/kernel/debug/max77705-typec/retry`
   runs the sequence again.
7. Unplug during the first 5 s after plug, replug at once: discovery must start again (state not stuck).
8. **Boot with the monitor attached** (artifact 33's no-reply case): record `dmesg | grep altmode:` and `altmode`.
9. In steps 3, 4 and 8 also record `lsusb`: the monitor's hub and touch panel must stay enumerated.
10. Regression: charger on 5 V charges as before; `srccap` output as with merged2.

**Stop** on `USBC reset` in dmesg, repeating attach/detach lines or USB devices dropping: `echo N > $P/dp_altmode_source`,
replug, report.
