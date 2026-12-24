arm64: dts: exynos2100: add the p3s haptics I2C bus (USI00) (#232)

## What and why

The stock p3s device tree has a Cirrus `cs40l25a` at `0x40` on `hsi2c_0` (`0x10550000`). Mainline has no node for that bus, and the STATUS row "Vibration motor (haptic)" records it as not measured (#232).

This adds:

- `exynos2100.dtsi`: `usi_0` / `hsi2c_0` (disabled by default) and the `hsi2c_0_bus` pins (`gpp0-0`, `gpp0-1`), 400 kHz
- `exynos2100-p3s.dts`: enables both

No `haptics@40` child node is added: there is no in-tree driver or binding for this chip.

## Test evidence

On an SM-G998B, on our own v103-based integration kernel (not on current `main`), with these bus nodes plus a `haptics@40` child node and an out-of-tree driver module:

```
cs40l25 0-0040: Cirrus Logic CS40L25A revision B1
cs40l25 0-0040: DSP1: Firmware: 1400c3 vendor: 0x2 v8.8.1, 3 algorithms
input: cs40l25-haptics as /devices/platform/soc@0/105500c0.usi/10550000.i2c/i2c-0/0-0040/input/input3
```

Before any driver was bound to the chip (module not loaded), a raw read of its device ID register over this bus answered correctly:

```
# i2ctransfer -y 0 w4@0x40 0 0 0 0 r4
0x00 0x40 0xa2 0x5a
```

Seen in the same log, before the driver was changed to split its firmware download:

```
exynos5-hsi2c 10550000.i2c: tx timeout
cs40l25 0-0040: DSP1: cs40l25a.wmfw.13: Failed to write 5400 bytes at 0 in YM_PACKED: -110
```

So long single transfers time out on this bus. This patch does not change that.

On this branch: `exynos2100-p3s.dtb` builds with `W=1` (LLVM); no warning names the new nodes. `checkpatch.pl --strict`: 0 errors (warnings only for the `Co-Authored-By` trailer).

Host tests: the `p3s-rescue/scripts/test-*.sh` scripts that read these DTS files or cover haptics pass (`test-haptic-audit.sh`: 9 passed, 0 failed). `test-docs-consistency.sh` gives 79 passed, 2 failed both with and without this change (stale `main` SHA pins).

## Limits, not tested

- The DTB from this branch was not booted. The ID read above was done with the child node present in the device tree but no driver bound to it, so the bus itself was exercised without a driver; a tree without the child node at all has not been booted.
- Haptic output is not part of this change and needs a driver and firmware that are not in the tree.

Refs #232

🤖 Generated with [Claude Code](https://claude.com/claude-code)
