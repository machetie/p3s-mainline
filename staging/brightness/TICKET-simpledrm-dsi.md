# Ticket: report the p3s panel as DSI-1 (kernel, simpledrm)

Why: Denial pairs a backlight only with a connected connector named `eDP-*`, `LVDS-*`
or `DSI-*` (compositor/system-controls/src/system_controls/brightness.rs:571-579,
601-672 at b6e73218). Our panel is `Unknown-1`. No config, udev rule or helper changes that.

Where: NOT `dp/p3s_dpkms` (that drives the DP card only). The panel is simpledrm:
`drivers/gpu/drm/sysfb/simpledrm.c:869-870` (seen in src/wt-merged and src/wt-extdisp).
`CONFIG_DRM_SIMPLEDRM=y` (build/v103-extdisp/.config), so this needs a new kernel image.

Proposed change (not applied, not built, not tested):

```diff
 	connector = &sdev->connector;
 	ret = drm_connector_init(dev, connector, &simpledrm_connector_funcs,
-				 DRM_MODE_CONNECTOR_Unknown);
+				 of_machine_is_compatible("samsung,p3s") ?
+				 DRM_MODE_CONNECTOR_DSI : DRM_MODE_CONNECTOR_Unknown);
```

No device-tree or backlight driver change. The backlight does not need to be a child of
the connector: with exactly one connected internal connector and exactly one
`/sys/class/backlight` entry, Denial pairs them anyway (brightness.rs:652-654).
A second backlight device would break the pairing.

Must change in step (the output is renamed):
- staging/denial/p3s-denial-run:22 (`conn=Unknown-1`), see p3s-denial-run.snippet
- staging/denial/outputs.conf:1 and the copy installed on the phone, see outputs.conf.snippet
- niri fallback: staging/desktop/config.kdl:16,108; staging/boot-niri/p3s-outputs:5;
  staging/desktop/README.md:86; comment in staging/desktop/99-p3s-monitor-touch.rules:2

Other Denial behaviour keyed on the same prefix: built-in panel lid/monitor-cover policy
(compositor/src/bin/deniald/output_policy.rs:17-19) and touch-to-output fallback
(compositor/src/bin/deniald/wayland_frontend/input.rs:194-199). Saved per-output settings
under `Unknown-1` may not carry over.

Done when: `ls /sys/class/drm` shows `card*-DSI-1`; the Denial log says
`registered the kernel backlight provider outputs=1`; the slider changes
`/sys/class/backlight/s6e3had-backlight/brightness`.

Also check (test on the watchdog image): once paired, Denial fades the backlight in 8 ms
steps (brightness.rs:15-16). The omnipha log lists a DSIM FIFO timeout under GPU load
(#151, fixed there, stress-tested with 120 writes). Drag the slider during GPU load and let
the screen idle-dim; `dmesg` must show no `exynos-dsim-backlight` timeouts.
