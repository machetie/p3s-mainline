# 29. Desktop staging (niri config, unit, installer)

**Status: files prepared in `staging/desktop/`, nothing run on the phone.**

- Touch: niri 26.04 has one global `touch { map-to-output }` (wiki; `backend_ext.rs`, `niri.rs output_for_touch`).
  Workaround: map to phone, per-device udev `LIBINPUT_CALIBRATION_MATRIX="4 0 1 0 1.012184 0"` on 222a:0001.
  Source-checked (no clamp in niri or libinput 1.30.0 source; phone's libinput version not checked), untested.
- Squeekboard: likely hidden because gsettings `screen-keyboard-enabled` defaults false (`p3s-osk start` sets it). Inferred from source.
- Locale: `LANG=C.UTF-8` in config and unit.
- Checks: `niri validate` valid; `sh -n`, `udevadm verify` ok; `systemd-analyze verify` fails only on files absent from the laptop.
- Commands, rollback and the untested list: `staging/desktop/README.md`.
