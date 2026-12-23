# DP results on the phone (2026-12-23)

- Stage A/B: AUX, EDID, 4-lane HBR training, BIST bars at 1080p60: owner saw the colours.
- Slice 1: `decon fb 0 2 4 24414` (window 0, DMA channel 2, format code 4, 148500 kHz) shows a live
  1440x1080 crop of the panel framebuffer (0xfa000000) on the monitor at ~60.7 fps. Owner confirmed: text
  visible, live updates, colours correct (red is red, blue is blue), phone panel undisturbed.
- Needed: CMN0051 bit 6 ROPLL_EN (param `ropll`); without it the link drops when DECON2 feeds the stream.
- `decon bg` (no window): black screen, frame count 0. DECON2 needs an enabled window.
- Panel: DECON0 window 2, DMA channel 1, format 0. Owner-map encoding 0 = DECON0, 7 = free confirmed.
- Boot with the monitor attached works (132 s to Wi-Fi); alt mode stays 1 until a replug.
- Slice 2: `decon ram` pattern (alloc_pages at 0x81000000) looks correct to the owner: the display DMA reads ordinary RAM by physical address. 59.998 fps at 148500 kHz. `fbat fb200000`: no error bits.
- `decon flip`: after flip to fa08ca00 and back to fa000000 the owner saw the console image wrapped horizontally (back half of the text on the left). The flip path is wrong (base or shadow SRC_SIZE). Fixed by decon off + decon fb. Do not use flip until fixed.
- KMS driver (p3s_dpkms backend=decon2, 1280x720 buffer): modetest SMPTE bars visible on the monitor, confirmed by the owner.
- Hard hangs when stopping getty@tty1 with a monitor attached were NOT the DP drivers: serial-getty@ttyGS0 with no USB host hangs the system (unboundsrv documents it). Fix applied on the phone: `systemctl mask serial-getty@ttyGS0`. Reproduced 4 times before the fix, 0 after.
- niri 26.04 runs with DP-1 (p3s_dpkms decon2, 1280x720 on the wd kernel) as a second output next to the panel; works with the phone as power source too (MAX77705 firmware enters DP itself; orient 1 needs pn_inv=0, orient 2 pn_inv=1; sw_sel follows usb_dir).
- Touch on the external monitor (ILITEK 222a:0001) works with niri `touch { map-to-output "DP-1" }`: owner confirmed taps and drags land correctly. Phone touch is then also mapped to DP-1 (niri has one global mapping).
- Caveats (2026-12-23): the pn_inv rule (orient 2 inverted, orient 1 not) rests on two runs that also differed in power role. The "connected" rule (host + source counts as a DP sink) is too wide for hubs/USB sticks: fix before autoloading. merged1/ module builds predate these edits: rebuild, and re-check the copied max77705 struct against src/wt-merged. Monitor unplug while niri runs: untested. First merged-1 boot must be on the laptop cable.
- merged-1 kernel (boot-v103-merged1-hs.img) installed 2026-12-23 and boots on the laptop cable (116 s to SSH): NO_HZ_IDLE, dp_altmode=2 default, debugfs retry, CMA 64 MiB. The pinned `linux,cma` DT node was rejected ("invalid alignment property"); CMA was auto-placed at 0xf6000000. Fix the node. Rollback on the phone: /root/boot-before-merged1.img + /root/modules-before-merged1. Phone scripts: /root/dp/start-ext.sh, stop-ext.sh (modules in /root/dp/merged1).
