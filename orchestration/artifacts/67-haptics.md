# 67. Haptics: CS40L25A, out-of-tree module and DT patch

2026-12-23. **Built only. The phone was not contacted; nothing was loaded or flashed.**
Labels: V = verified in source or files, I = inferred, A = assumed.

**Verdict: the first test needs a new DTB (a new boot image).** merged6 has no I2C node at `0x10550000`, so there is
no adapter for `new_device`, and `CONFIG_OF_OVERLAY` is off (V). No module-parameter fallback was added.

## Outputs
| Path | What |
|---|---|
| `drivers-oot/cs40l25/` | driver, `Kbuild`, `Makefile` |
| `out/extmods-haptics/cs40l25.ko` | `94cc38c540ea41b8e810083df94e6d447637f4a9997fdf7d5dc242021ea28ed4`; vermagic equals `p3s_dp.ko`'s (V) |
| `out/extmods-haptics/{SHA256SUMS,build.log}` | build with `W=1`, no warnings; `checkpatch --strict` 0/0/0 (V) |
| `patches/haptics/0001-...patch` | DT: USI00 `usi_0`/`hsi2c_0`, pins, `haptics@40` |

## Hardware, from the vendor device tree
Sources: FlopKernel `p3s_eur_openx_w01_r{02,16..22}.dts` and exy2100 `..._r22.dts`. The boost values, reset and IRQ
cells are the same in all eight FlopKernel revisions; exy2100 r22 agrees (V).

| Item | Value |
|---|---|
| Part | `cirrus,cs40l25a` (V); DEVID `0x40A25A`, REVID >= `0xB1` expected by the driver |
| Bus, address | `hsi2c_0` = `0x10550000` (USI00, sysreg offset 0x04, SPI 516, SCL `gpp0-0`, SDA `gpp0-1`), `0x40` (V) |
| Speed | vendor 1 MHz; the patch uses 400 kHz for first bring-up (choice) |
| Reset | `gpg0-0`, low = reset (vendor drives 0, then 1) (V); patch uses `GPIO_ACTIVE_LOW` because this driver asserts with 1 |
| IRQ | `gpm18-0`, level low (`v.c` uses `IRQF_TRIGGER_LOW`) (V) |
| Boost | L = **1000 nH**, C = **4 uF**, Ipk = **3100 mA** (vendor `boost-ipk`, here `boost-peak`) (V) |
| Boost voltage, OVP | not in vendor DT; both drivers default VBST to 11000 mV and leave OVP alone (V) |
| Supplies | no VA/VP in the vendor node; regulator core gives dummies; rails assumed always on (A) |
| Clock | `cirrus,refclk-gpio2`: 32.768 kHz on GPIO2, handled by the B1 ROM (vendor comment); the source is assumed to be always on: `exynos2100-p3s.dts` has no 32 kHz clock provider to reference (A) |
| LRA f0, ReDC, Q | **none in the DT** (V). Vendor sets them at run time through `f0_stored`, `redc_stored`, `q_stored` (V); the factory values are probably on `/efs` (I). This driver writes none, so firmware defaults apply |
| Not carried over | `gpio1-mode`, `amp-gnd-stby`, `auto-recovery`, `hiber-enable`, Samsung intensity tables |

## Driver choice
- torvalds/linux: `gh search code cs40l25` finds only Sony DT comments, no driver; `cs40l26` returns nothing (V). `cs40l50` is another chip.
- **Taken:** `drivers/input/misc/cs40l25.c` (1056 non-blank lines) from denialwm/linux-perpetua `perpetua/v7.3`
  `6aadb3824a35`; original sha256 `aa169972471da22cdd7d8f05eb444330bfd03ca11f63192dc952d981dee3d890`.
  It is small, uses `cs_dsp` (`CONFIG_FW_CS_DSP=y`), regmap-i2c and input FF. SPDX `GPL-2.0`,
  `MODULE_LICENSE("GPL")` (V). Its boost tables and register writes follow Cirrus/Google `cs40l2x` (its header).
- Vendor `drivers/vibrator/cs40l2x/` (about 330 kB, Android sysfs ABI) is the reference only.
- **One change:** the optional `<firmware-name>.bin` load is removed; `cs_dsp_load_coeff` is static in our tree (V).

Perpetua's `cs_dsp` differs from merged6's only in that export, cleanup on the `power_up` and `run` error paths, and a
return-value fix in `cs_dsp_wseq_write`, which this driver does not call; `wmfw.h` is identical (V by diff). None is
needed for a successful load, so no `cs_dsp` patch. The `.wmfw` header is Halo core, format 3, which our loader
accepts (V).

## Firmware
Install to `/lib/firmware/`:

| File | Source | Needed |
|---|---|---|
| `cs40l25a.wmfw` (38224, `fb22d3b8...`) | `firmware-stock/from-phone/` (same bytes as `vendor-fw-HZC2/firmware/`) | yes; contains all required control names (V) |
| `cs40l20.bin` (8808, `7a49b62b...`) | `firmware-stock/from-phone/` only | yes (wavetable) |

- The vendor also loads `cs40l25a_exc.bin` and `cs40l25a_f0.bin`. Both are 48 bytes holding only a name block, with no
  coefficients (V by hex dump), so not loading them changes nothing.
- `cs40l25a_clab.wmfw` + `.bin` (closed-loop braking) cannot be used fully: its `.bin` has data this build does not
  load. Keep the default firmware.
- No note records how `from-phone/` was filled (A: from this phone). `cs40l20.bin` is **not** in the HZC2
  `vendor/firmware` extraction on the laptop or <build-host>, so its path on the phone's stock partitions is **unknown**; use
  the laptop copy (sha256 `7a49b62b8e9f35eb95a8c60bb361610842d3ffd564e902c2f2195998d6d021cd` as listed in
  `from-phone/SHA256SUMS`). The other files can be re-read from the stock vendor partition, a
  logical ext4 partition inside partlabel `super`; map it read-only (`lpunpack`/`dmsetup`, extents from LP metadata,
  as artifact 17 did offline), then `mount -t ext4 -o ro,noload`; the `cs40l25a*` files are in `/firmware/`. Whether `super` still
  holds it on the phone was not checked.
- **Without firmware** probe fails and no input device appears. No ROM buzz: the driver shuts the ROM's basic mode
  down before loading.

## Userspace
- One evdev device `cs40l25-haptics`: `FF_RUMBLE`, `FF_PERIODIC` (`FF_CUSTOM` with one s16 = wavetable index >= 1),
  `FF_GAIN`. No sysfs interface.
- `length` 0 means run until stopped (firmware timeout about 174 s), so always set a length.
- `hapticd` (phonewave `services/haptics/hapticd`): Rust system daemon, D-Bus `org.hapticd`, needs `FF_RUMBLE` and
  the udev tag `HAPTICD_DEVICE=1` (its `70-hapticd-builtin.rules` tags non-USB, non-Bluetooth, non-virtual FF inputs);
  needs D-Bus, libudev and logind or `allow_uids`. Do **not** copy oriole's `effects` indexes: their wavetable differs
  or may differ (A).

Test (as root; 100 ms, quarter strength; needs `python3`):
```
python3 -c 'import fcntl,glob,os,struct,time;d=next(p for p in glob.glob("/sys/class/input/event*") if open(p+"/device/name").read()=="cs40l25-haptics\n");f=os.open("/dev/input/"+d.split("/")[-1],os.O_RDWR)
e=bytearray(struct.pack("HhHHHHH2xHH28x",0x50,-1,0,0,0,100,0,0x4000,0));fcntl.ioctl(f,0x40304580,e)
os.write(f,struct.pack("llHHi",0,0,0x15,struct.unpack_from("h",e,2)[0],1));time.sleep(0.4)'
```

## On-phone test list (lead; not run)
1. Apply the DT patch to a build copy, build the `-hs` DTB and boot image, keep the merged6 image for rollback.
   The patch passes `git apply --check` on `wt-merged6`; the patched DTB compiles with the same two warnings as the
   unpatched one (V); no Image or boot image was built with it.
2. After boot, without the module: `ls -d /sys/bus/i2c/devices/i2c-*` and pick N with
   `readlink -f /sys/bus/i2c/devices/i2c-N | grep 10550000`. Check `dmesg | grep -iE '10550000|105500c0'`.
3. Read-only ID (`i2cget` cannot send 32-bit register addresses):
   `i2ctransfer -y N w4@0x40 0 0 0 0 r4` -> `0x00 0x40 0xa2 0x5a`;
   `i2ctransfer -y N w4@0x40 0 0 0 4 r4` -> last byte `0xb1` or higher.
   A NAK before the module has loaded is **inconclusive**: the chip may still be held in reset.
4. Copy the two firmware files, then `insmod cs40l25.ko` (no `depmod`, no autoload yet).
5. `dmesg`: expect `Cirrus Logic CS40L25A revision ..` and `Firmware 0x..., N waveforms`. That line confirms the ID
   (with the driver bound, `i2ctransfer` reports busy; do not force it).
6. Run the test once. Touch the phone: warm or not. `dmesg` again. Then longer or stronger.

**Stop conditions** (`rmmod cs40l25`, which asserts reset): wrong DEVID; any `boost short/undervoltage/overvoltage`,
`amplifier short`, `overtemperature`, `temperature rise` or `DSP fault` line; `No acknowledgment` repeating; vibration
that does not stop; heat near the motor; rattling or harsh noise; an interrupt count for `cs40l25a` in
`/proc/interrupts` that keeps rising while idle; I2C errors on `hsi2c_1` (display PMIC, same USI00 block) or display
faults.

## Risks
- Nothing has run. Whether it works on p3s is unproven.
- **Class H:** vendor lets boost voltage track the signal; this driver holds VBST at 11 V. That is within the range the
  vendor itself uses (fixed for CLAB and f0 waves) but is not the vendor's normal setting. More power, more heat (I).
  `cirrus,boost-ctl-millivolt` can lower it.
- No calibration and no excursion data beyond the firmware's own, so keep first tests short and weak.
- The new USI and pin setup is inferred from the vendor tree and mainline's pattern, not run.
- `hapticd`, python and `/dev/input` naming on the phone were not checked.
