# Denial: mapping a touchscreen to an output (p3s, 2026-12-23)

Question: touch on the USB-C monitor (ILITEK 222a:0001) does not work while one Denial session drives DSI-1 and DP-1.

Marks: **[S]** read in source, **[P]** seen on the phone (read-only), **[I]** inferred. **Nothing was applied or tested.**

Sources:
- `D:` = https://github.com/denialwm/denial/blob/b6e73218/compositor/src/bin/deniald/ (tag v0.7.7; the phone has `denial 0.7.7-1` **[P]**)
- `L:` = https://gitlab.freedesktop.org/libinput/libinput/-/blob/1.33.1/src/ (the phone has `libinput 1.33.1-1` **[P]**)

## Answer in one line
Denial binds a touchscreen to an output by the udev property `WL_OUTPUT=<connector name>`. There is no Denial config key for it.

## 1. Mechanism

- libinput reads `WL_OUTPUT` from udev when it creates the device (`L:udev-seat.c#L139-L140`) and returns it from `libinput_device_get_output_name()` **[S]**. `WL_OUTPUT` is in the phone's `libinput.so.10`, and `deniald` imports `libinput_device_get_output_name` **[P]**.
- Denial calls it as `device.output_name()` in `resolve_touch_output_index` (`D:wayland_frontend/input.rs#L182-L203`) **[S]**:
  - property set: the output whose connector equals the value, exactly (`DP-1`, `DSI-1`);
  - property unset: the first `DSI-`/`eDP-`/`LVDS-` output, otherwise the output matching `touch_bounds` (the first output).
- The resolver consults only `output_name()` and those two fallbacks, so no setting takes part **[S]**. `/root/.config/denial/settings.json` holds only layout and power keys **[P]**.

## Why monitor touch fails now

1. event4 has no `WL_OUTPUT`. It only has the identity `LIBINPUT_CALIBRATION_MATRIX` from `/run/udev/rules.d/99-zz-p3s-denial.rules` **[P]**.
2. So the ILITEK is mapped to DSI-1, the phone panel **[S]**.
3. At the time of the first check, `denialctl outputs` showed `DP-1 active 0,0` and `DSI-1 powered off 1920,0` **[P]**.
4. A touch whose output is not powered is dropped (`D:wayland_frontend/input.rs#L2665-L2695`, `D:screen_off_touch.rs#L31-L50`) **[S]**.

So contacts are discarded **[S]+[P], not observed live**. With the phone panel lit, they would land on the phone screen instead **[I]**.

## 2. Fix lines

udev rules:

```
SUBSYSTEM=="input", KERNEL=="event*", ATTRS{idVendor}=="222a", ATTRS{idProduct}=="0001", ENV{LIBINPUT_CALIBRATION_MATRIX}="1 0 0 0 1 0", ENV{WL_OUTPUT}="DP-1"
SUBSYSTEM=="input", KERNEL=="event*", ATTRS{name}=="s6sy761", ENV{WL_OUTPUT}="DSI-1"
```

The second line is optional: the phone touchscreen (event0, no `WL_OUTPUT` **[P]**) already falls back to DSI-1 **[S]**. The first line is the fix.

Where: `/usr/local/bin/p3s-denial-run`, the one-card branch, line 29 (same in `staging/panel-kms/p3s-denial-run`). The script rewrites the rules file at each session start, so editing only the file in `/run` does not persist **[P]**. Replace the `echo ... >` line with:

```sh
  printf '%s\n' \
    'SUBSYSTEM=="input", KERNEL=="event*", ATTRS{idVendor}=="222a", ATTRS{idProduct}=="0001", ENV{LIBINPUT_CALIBRATION_MATRIX}="1 0 0 0 1 0", ENV{WL_OUTPUT}="DP-1"' \
    'SUBSYSTEM=="input", KERNEL=="event*", ATTRS{name}=="s6sy761", ENV{WL_OUTPUT}="DSI-1"' \
    >/run/udev/rules.d/99-zz-p3s-denial.rules
```

The old two-card `desk` branch (line 68) needs no change: there the monitor's card has no DSI output.

## 3. Applying without a session restart

Possible in principle. libinput reads the property only when it adds a device, and its hotplug handler acts only on `add` and `remove` (`L:udev-seat.c#L215-L218`) **[S]**:

- the launcher's `udevadm trigger --action=change` does **not** update a running session;
- a synthetic `add` alone is discarded as a duplicate (`filter_duplicates`, `L:udev-seat.c#L44-L70`, called at `#L107`) **[S]**.

So the device has to be removed and added again (if it is absent at the time, writing the rules and reloading before the next plug-in is enough). After writing the rules:

```sh
udevadm control --reload
# then unplug and replug the monitor (also drops DP-1; not tested)
```

Check: `udevadm info /dev/input/event4 | grep WL_OUTPUT` (the event number may change).

Untested alternatives **[I]**:
- `udevadm trigger --action=remove /sys/class/input/event4; udevadm trigger --action=add /sys/class/input/event4; udevadm settle`. logind also sees the synthetic remove and may revoke the device; not checked.
- Toggle `/sys/bus/usb/devices/1-1.4/authorized` 0 then 1 (the device path seen today). The launcher's comment says the monitor's hub can go silent after some restarts.

A session restart (or the next boot) also applies it **[I]**.

On Denial's side, removing a device clears its cached mapping (`input.rs#L2549-L2558`), and output reconfiguration clears the whole cache (`topology.rs#L555`, `window_state.rs#L1105-L1109`) **[S]**. So the touch panel appearing before DP-1 should not stay mismapped **[I]**.

## 4. Fallbacks: the two suggested ones do not work

**Calibration matrix.** Denial clamps the normalised touch position to 0..1 and then places it inside one output's rectangle (`project_touch_position`, `input.rs#L286-L302`) **[S]**. A matrix cannot move a touch from DSI-1 to DP-1: DP-1 spans layout x 0..1920 and DSI-1 spans 1920..2400, so a touch at monitor fraction `u` would need DSI-1 fraction `x' = (1920u - 1920)/480 = 4u - 4`, which is zero or negative and is clamped to DSI-1's left edge **[I, from the source]**.

For reference only, on a compositor that maps unbound devices over the whole layout (2400x1080 logical: DP-1 1920x1080 at 0,0; DSI-1 480x1067 at 1920,0), the matrices would be monitor `0.8 0 0 0 1 0` and phone `0.2 0 0.8 0 0.988 0`. **Do not use these with Denial.**

**Only DP-1 enabled.** With the one-card driver, a disabled DSI-1 counts as a "dark panel", and an unbound touchscreen is then ignored (`input.rs#L212-L235`; upstream test `dark(None, ["DSI-1"], ["DP-1"])` is true) **[S]**. With `WL_OUTPUT=DP-1` set, it keeps working with the phone screen off **[S]**.

**What would work:** the old two-card path (monitor alone on the `p3s_dpkms` card, phone on simpledrm), where an unbound touchscreen falls through to the only output **[I]**. That gives up the one-session setup.

## Not verified
- No live touch test, and no rules or replug applied.
- `libinput list-devices` is not installed on the phone.
- One mid-task `denialctl outputs` listed only DSI-1. A later check (07:45 UTC, no reboot, same session) showed the same state as the first one again; cause of the gap not examined.
- `udevadm verify` on the laptop accepts both rule lines; the phone was not used for that.
- That the packaged binary was built exactly from tag v0.7.7 is assumed from the version number.
- Input-deck side effect: once the ILITEK is bound to DP-1, `input_deck.rs#L18-L37` will count DP-1 as a touch output, which may change what the shell offers for on-screen input there. Not examined.
