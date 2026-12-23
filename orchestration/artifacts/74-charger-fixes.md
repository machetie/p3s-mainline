# 74. MAX77705 charger fixes ported from omnipha (roadmap B1)

Labels: **[V]** verified in source or command output. **[I]** inferred. **[A]** assumed.
Branch `charger-fixes` on `689dd2807`, worktree `src/wt-charger` (laptop and <build-host>). Patches: `patches/charger/`.
No boot image built. Phone not contacted. Nothing pushed.
Base drift: `merged7` is at `67b3aa22f` on both hosts, ahead of `689dd2807` by a DTS-only change (38 lines). The
branch does not contain it. [V]

## Read first

- **The headline fix does nothing on p3s yet.** `p3s_battery` has no `constant-charge-current-max-microamp`, so the
  new probe-time write never runs and the charge current stays what the bootloader left. [V DTS, driver]
- The one-line change that would turn it on (not applied, **your decision**):
  `constant-charge-current-max-microamp = <3150000>;` in `p3s_battery` (`exynos2100-p3s.dts`).
  3150 mA is stock's `max_charging_current` as recorded in [artifact 37](37-pd-request.md). [I, DTB not re-read]
  This driver has no temperature-based current step-down [V: no such code in `max77705_charger.c`]; stock reduces
  current when hot or cold [A]. A lower first value is safer.

## Commits

Source repo `R` = `omnipha/linux-samsung-s10-exynos9820`. Author of all three: sprintberlin. [V]

| Upstream | Ours | Patch | Fixes |
|---|---|---|---|
| [`65c7db5cb`](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/65c7db5cb) | `e8ca463db` | 0001 | Writes the battery CC limit at probe (if DT has it); prefers `constant-charge-voltage-max` for float voltage and checks the result |
| [`ecc21e7e9`](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/ecc21e7e951c) | `34f5911dc` | 0002 | Fuel gauge trusts the charger's `Full` instead of flapping near full |
| [`861096d2a`](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/861096d2a) | `30ec3b19b` | 0003 | I2C read errors are returned, not turned into random values; unknown VBUS code gives `Unknown`; input over-voltage is reported even when not "online" |

`ecc21e7e9` is **not** named in the hardware matrix. 0003 will not apply without 0002: a context line of its
`get_charge_type` hunk exists only after 0002's charger change [V, patch text]. To drop the fuel-gauge change,
remove only the `max17042_battery.c` hunk of 0002. That hunk is live on p3s: `max17042_battery.c` binds
`maxim,max77705-battery`, and `BATTERY_MAX1720X` is off. [V]

### Port differences and interaction with the merged6 current clamp

- The clamp (`MAX77705_CURRENT_CHG_MAX` = 63 x 50000 = 3150000 uA) **is kept**. The header is unchanged. [V]
- 0001: `max77705_set_integer()` is replaced by `max77705_set_charge_current()` with the same limits, now shared by
  the sysfs write and the probe write. Behaviour of the sysfs write is unchanged. [V diff]
- 0001: upstream's input-current rewrite is **not** taken. Ours already has the `(val / 25000) - 1` encoding, plus
  the PD power cap and `input_lock`. [V]
- 0001: the float voltage stays 4.4 V with the current DT (no `constant-charge-voltage-max`). [V]
- 0002: upstream's `get_status` change was already in our file. Added by us instead: `get_charge_type()` returned
  `POWER_SUPPLY_STATUS_NOT_CHARGING` (3 = `CHARGE_TYPE_FAST`) with charging disabled; now `CHARGE_TYPE_NONE`. [V]
- 0003: does not touch the clamp. The prequalification `HEALTH_GOOD` line was already in ours. One contact with our
  PD code: if reading CHGIN_LIM fails, the `VOLTAGE_MAX` setter now returns the error and writes nothing, where it
  used to write a value derived from an unread variable. [V code]
- The sysfs write can still exceed the DT battery value (up to 3150 mA): the DT cap applies at probe only. [V]

### Not ported

- `9a2f32123ede` (Type-C/PD, OTG), `54bc4e90b254` (usb_type, MFD), `dd61ceee6abc` (wireless, UNO boost): features,
  overlapping our OTG, AICL and PD code.
- `omnipha/linux-samsung-s21-exynos2100` `main`: no change under `drivers/power/supply` or
  `include/linux/power` in `4e96a5b7b..origin/main` (`c3f0fc2bf`, local ref). [V]
- Follow-up to check: `9a2f32123ede` removes the AICL step-down loop because, per its comment, it fights a PD
  contract on S10+. We still have the loop. It runs only if the charger has an IRQ; our DT node has none, so it
  should be dormant. [V DT and code; I]

## Risk

| Patch | Risk |
|---|---|
| 0001 | Low as is. A probe error on the float-voltage write now fails the charger probe (before: ignored). Adding the DT line raises the risk: it changes real battery current |
| 0002 | Low. `Full` may be shown while load exceeds supply after end of charge. `Discharging` when unplugged is unchanged |
| 0003 | Low. Read paths; `health` or `status` can now return an error instead of a guess |

## Compile check (<build-host>, GCC 14.2.0) [V]

In `/home/<user>/s21Ultra/src/wt-charger`, `O=$HOME/s21Ultra/build/charger-w1`, `.config` copied from
`build/v103-merged7b-hs`, then `olddefconfig`:

`make O=$O ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j16 W=1 drivers/power/supply/max77705_charger.o drivers/power/supply/max17042_battery.o`

Run at `689dd2807` (`$O/base.log`) and at `30ec3b19b` (`$O/new.log`): both objects built, **0 warnings** in each.
Each patch was not compiled separately. No full build, no boot.

## Phone test (later, needs an image with the branch)

```sh
C=/sys/class/power_supply/max77705-charger; B=/sys/class/power_supply/max170xx_battery
grep . $C/{online,status,charge_type,health,constant_charge_current,constant_charge_voltage,input_current_limit,voltage_max}
grep . $B/{status,capacity,voltage_now,current_now,temp}
dmesg | grep -iE 'max77705|max170'
```

| State | Expected |
|---|---|
| Any | no probe error; `constant_charge_voltage` = 4400000; `health` = `Good` |
| Unplugged | `online` 0; battery `status` `Discharging` |
| Charger plugged, below 100 % | `online` 1; `status` `Charging`; `charge_type` `Fast` |
| Left plugged to end of charge | charger `status` `Full` and battery `status` `Full`, stable over 10 samples 30 s apart |
| `constant_charge_current` | same value as on the previous image (DT line not added) |

Write test, only while plugged, battery 20-80 %. Lower the current only:

```sh
old=$(cat $C/constant_charge_current)
echo 500000 | sudo tee $C/constant_charge_current   # read back: 500000
echo "$old" | sudo tee $C/constant_charge_current   # read back: $old
```

Do this only if `old` is at least 500000. Do not write 3200000: it really sets 3.15 A.

If the DT line is added later: after boot, `constant_charge_current` must read the DT value rounded down to 50000.
Watch `temp`, `current_now` and `voltage_now` every 30 s.

**Stop (unplug the charger)** if: `temp` >= 450 (45.0 C); `voltage_now` > 4420000; `health` is not `Good`;
`constant_charge_current` reads above what was set; or I2C errors repeat in `dmesg`. [A: thresholds are
conservative choices, not taken from stock]

Observation for 0002 (not a stop condition): probe disables the charger restart threshold, and the gauge now says
`Full` as long as the charger does. After `Full`, stay plugged and sample `capacity`. If it falls well below 100
while both still read `Full`, record that 0002 is masking a missing recharge. [I]

Not testable from sysfs: the disabled-charger `charge_type`, input over-voltage, and I2C error paths.
