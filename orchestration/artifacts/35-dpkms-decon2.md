# 35. `p3s_dpkms` `decon2` backend

**Built, not run on hardware.** Built on <build-host> with `W=1`, all four exit 0, 0 warnings.

| Kernel (build dir) | Module | sha256 |
|---|---|---|
| running: `v103-extdisp-wd-hs` | `dp/p3s_dp/wd/p3s_dp.ko` | `2150f9e32257fe15893339de8541ec5e15f044974fbf3ce5ecadc541526509be` |
| | `dp/p3s_dpkms/wd/p3s_dpkms.ko` | `4c0ff728ad2d3634cad30c2ef2d61ed511adbc2463fdb4f9188aaa7d13ee2441` |
| next: `v103-merged1-hs` (`src/wt-merged`) | `dp/p3s_dp/merged1/p3s_dp.ko` | `833da4b59d540962323f6920a5edc0d419c069e24c387c70c7b7e26221e347a8` |
| | `dp/p3s_dpkms/merged1/p3s_dpkms.ko` | `e823304e031168cd624ca1668874c0cf95c531c61a316de49e70f34ea67254ff` |

**Both sets have the same vermagic (`7.3.0-p3s-rescue+`): insmod will not catch the wrong one. Check sha256.**

`p3s_dpkms.ko` now needs `p3s_dp.ko` loaded first, also with `backend=dummy`. Build `p3s_dp` first
(`Module.symvers`); `p3s_dp/Makefile` needs `O=... W=1` on the command line. The merged1 set was built from a
copy of the sources in <build-host> `~/s21Ultra/dp-merged1/` with `KDIR=.../src/wt-merged`.

## Resolution per kernel

- **merged1** (`CONFIG_DMA_CMA`, 64 MiB default CMA in `0xa0000000-0xafffffff`): 1920x1080, buffer from
  `dma_alloc_wc`. No parameters needed.
- **running kernel** (no CMA, order 10 max): **1280x720**. The connector offers only 1280x720@60 and the wire
  still carries 1080p60 at 148.5 MHz, picture centred 1:1 in a black border.

## API (`dp/p3s_dp/p3s_dp.h`)

| Function | Effect |
|---|---|
| `p3s_dp_sink_state(&orient, &dp_mode)` | max77705 orientation and `altmode == 7`; no hardware access |
| `p3s_dp_get_edid(orient, buf, len)` | restore, `recon clk gates link iso apb canary aux phy gpio dpcd` if AUX is not up, then EDID |
| `p3s_dp_link_up(orient)` | the above, `edid`, `train`; keeps a link whose DPCD 202-204 is still good; restores on error |
| `p3s_dp_scanout_start(fb)` | `decon` start, window 0, DMA channel 2, 148500 kHz; on failure `decon off` |
| `p3s_dp_scanout_stop()` | `decon off`; the link stays trained |
| `p3s_dp_restore()` | `restore` |

The debugfs commands call the same functions and are unchanged. They are not blocked while KMS is active; a
`restore` or `decon off` typed there takes the KMS picture down.

**Deviation: sink state is read from a private struct.** `max77705_typec.c` exports nothing and registers no
typec altmode, so `p3s_dp` finds its i2c client and reads `dev_get_drvdata()` through a copy of
`struct max77705_typec` (checked: driver name, two back pointers, value ranges; read without the driver's lock).
Checked: the running kernel's source file equals the local one and its object is newer; `src/wt-merged` changes
only the alt-mode work and adds a debugfs `retry` file, not the struct. Next kernel: add an exported accessor
and delete the copy. If the check fails and `orient=1|2` is set, `detect` reports connected permanently;
without `orient` it reports disconnected.

## Buffer

Tried in order: `dma_alloc_wc` at 1920x1080 (needs CMA, or a max order of 11); the region
`scanout_phys=`/`scanout_size=`; `dma_alloc_wc` at 1280x720. `alloc_contig_pages` is not used: it cannot take
pages from the CMA area.

The DMA address is the physical address (no IOMMU on this device, no `dma-ranges`); the driver checks it against
`page_to_phys` of the CPU mapping and fails with "is not physical" otherwise. The mapping is write-combined, so
`flush()` is one `wmb()`; the CPU only writes the buffer. One fixed buffer, damage is copied into it.
**The flip path is not used:** on the phone, `decon flip fa08ca00` then `decon flip fa000000` left the image
wrapped horizontally although base and SRC_SIZE read back normal; only `decon off` + `decon fb` fixed it.
Not fixed here. The owner confirmed the `decon ram` pattern, so the DPU reads ordinary RAM.

On a kernel without CMA, 1080p also works with a `no-map` node (e.g. `0xfb200000`, size `0x800000`) plus
`scanout_phys=0xfb200000 scanout_size=0x800000`. Without the node that fails on purpose: `memremap` refuses
System RAM.

## On-phone test

Use the set for the booted kernel. On merged1, read `1920x1080` for `1280x720` below and expect
`(dma_alloc_wc)` with an address in `0xa.......`; if alt mode did not start (monitor attached since boot),
`echo 1 > /sys/kernel/debug/max77705-typec/retry` should restart it.

Watchdog loaded, pstore confirmed, niri and other compositors stopped. Monitor **replugged after boot**
(booting with it attached leaves alt mode 1, which reads as disconnected). Remove any loaded `p3s_dp` first
(`stage.sh restore; rmmod p3s_dp`). Copy both new `.ko` files and check the sha256.

```sh
cat /sys/kernel/debug/max77705-typec/state      # want: altmode 7, orient 1 or 2
insmod p3s_dp.ko sbu_sel=0 pn_inv=1             # REQUIRED parameters; orient not needed (ropll defaults on)
insmod p3s_dpkms.ko backend=decon2
dmesg | tail -20     # "1280x720 buffer at 0x... (dma_alloc_wc)", "1280x720 scanout"
modetest -M p3s-dpkms -c                        # DP-1 connected, only 1280x720 modes
dmesg | grep -E 'decon2|api'                    # "sink connected, orient N": N must match the state file
modetest -M p3s-dpkms -p                        # CRTC id
modetest -M p3s-dpkms -s <conn>@<crtc>:1280x720-60      # Enter to quit
```

Expected on the monitor: SMPTE pattern, 1280x720 centred in black. Phone panel unchanged.
modetest reports success even when enable fails, so check dmesg for, in order: `api link up: 0`,
`decon: running, 148500 kHz, kms buffer`, `api scanout start: 0`. After quitting: `api scanout stop: 0`
(if the console/atomic state keeps the CRTC on, it appears at `rmmod`).

Then: run `-s` a second time (re-enable on the kept link, expect `api link up: 0` with no new training);
`-s ... -v` for page flips (no timeouts; watch for tearing or a wrapped image). Note that SST1
`MAPI FIFO UNDERFLOW` may be printed; record it only.

Hardware is first touched by `modetest -c` (stage A and EDID: `api recon: 0` ... `api dpcd: 0`, `EDID ok`),
not by insmod or the 10 s poll. `-s` adds training and DECON2. `no scanout buffer: -12` at insmod means no
free 4 MiB block: load soon after boot.

**Stop:** quit modetest, `rmmod p3s_dpkms`, `rmmod p3s_dp` (restores everything).
**Recover:** black screen with no error: `echo restore > /sys/kernel/debug/p3s_dp/cmd`, rmmod both, replug,
retry. `TIMEOUT: DECON2 still running` or `buffer ... is leaked`: save dmesg and reboot. Hang: watchdog.

## Not verified

- Nothing ran on the phone: the API path, the struct read, EDID through `get_edid`, restore followed by a new
  bring-up in one module lifetime, `decon off` then start again on a kept link.
- The DPU reading a write-combined `dma_alloc_wc` buffer (the proven `decon ram` used a cache-cleaned one), and
  on merged1 the DPU reading the CMA range at all (proven addresses: `0x81000000`, `0xfb200000`, the splash).
- The X byte: KMS pixels carry what userspace wrote (often `00`), `decon ram` used `ff`. A black picture with
  advancing frames and no error bits points here.
- `p3s_dp`'s other register work on the merged1 kernel.
- Hot-unplug is not handled. A replug inside one 10 s poll may go unseen until the next enable, which checks
  the link. An orientation change while enabled is ignored until disable.
- Pin assignment: `p3s_dp` uses `pins=C`; the max77705 driver configures D if the sink offers it.

## Left for niri (slice 6)

- Run this test on merged1 at 1920x1080-60.
- Finish the Mesa build (artifact 22); check niri drives this second card with Panfrost rendering.
- No vblank: flips are unthrottled and can tear (`drm_vblank_helper.h` timer is the candidate).
- Hotplug from the typec driver instead of the 10 s poll, and the exported accessor.
- Zero-copy flips only after the flip-path wrap is understood.
