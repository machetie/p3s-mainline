# 82: Volume keys on p3s (SM-G998B, rev 22, dtbo_idx 7)

Marks: **V** verified from a source, **I** inferred, **A** assumption. Read-only work; the phone was not contacted, nothing built.

## Answer
The DTS is right. Stock reads the keys as plain GPIOs on the same pads, the same way we do. **No DT or driver change is supported by the evidence.** The leading explanation for a level that never moves is that the key signal does not reach the pad (hardware) [I, not proven].

## Where stock wires them
Method: `mkdtboimg dump stock/HZC2-XSA/dtbo.img`, then `dtc`; `dtc` on the DTB carved from `vendor_boot.img`.

| Fact | Evidence | |
|---|---|---|
| Entry 7 has `custom[0]=0x16`, `custom[1]=0x20` (V); read as a revision range it covers rev 22 (I) | `dtbo.txt` | V/I |
| Down: `gpio_keys/button@2`, code 0x72, `gpios=<&gpa0 4 0x0f>`; up: `button@3`, 0x73, `<&gpa0 3 0x0f>`; debounce 15, `gpio-key,wakeup` | entry 7, `gpio_keys` node | V |
| All eight entries use gpa0-4 and gpa0-3 | `dtbo.0-7` | V |
| Pin groups `key-voldown`/`key-volup`: gpa0-4/gpa0-3, function 0xf, pud 0, drv 3 | entry 7, `fragment@90`, target `pinctrl_2` | V |
| `pinctrl_2` = `pinctrl@14EC0000`; the base DTB has no key node | stock DTB | V |
| Vendor bank table: cmgpeint gpa0 at offset 0x0, EINT 0x00, CON width 4 / DAT width 1, DAT at +0x04 | [pinctrl-exynos-arm64.c](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/34237952ad8c476c274856c997f7c6e4e92a9946/drivers/pinctrl/samsung/pinctrl-exynos-arm64.c) `exynos2100_pin_cmgpeint`, `exynos9810_bank_type_alive` | V |
| Ours is identical: `pinctrl_cmgpeint: pinctrl@14ec0000`, gpa0 at 0x0, same widths and offsets | `src/wt-merged7/.../exynos2100.dtsi:1267` (bank `gpa0:` at `:1275`); `pinctrl-exynos-arm64.c:130-132` and `:65-68` | V |
| Stock PMIC key node has one button, KEY_POWER; the vendor driver accepts only one | entry 7 `s2mps23-keys`; [s2mps23-key.c](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/34237952ad8c476c274856c997f7c6e4e92a9946/drivers/input/keyboard/s2mps23-key.c) `S2MPS23_SUPPORT_KEY_NUM (1)` | V |

| Vendor kernel config has the generic `CONFIG_KEYBOARD_GPIO=y`; the S2MPS23 key driver is a separate module | [gki_defconfig](https://github.com/exy2100/android_kernel_samsung_universal2100/blob/34237952ad8c476c274856c997f7c6e4e92a9946/arch/arm64/configs/gki_defconfig), `configs/samsung/exynos2100.config` (`KEYBOARD_S2MPS23=m`) | V |
| So stock reads volume through `gpio_keys.c` | DT `compatible` plus that config; not observed on a running stock system | I |

So: no key matrix, sensor-hub or PMIC route for volume in the stock DT [V for the DT].

## Ruled out
- Wrong pad or wrong register base: table above. [V]
- The 0x0f flag cell against our `GPIO_ACTIVE_LOW`: bit 0 is active-low; the vendor `gpio_keys.c` takes the flags from DT (`:497`) and uses only active-low for the level and trigger (`:539`, `:571`). The other bits do not change what DAT reads. [I]
- Boot-time pin state: the only `initial-state` entry for this controller is gpa0-6 (`fragment@119`). [V]
- Controller or clock dead: touch and Type-C interrupts use gpa1 on the same controller (`exynos2100-p3s.dts:526,563`); omnipha marks touch owner-confirmed (`STATUS.md:37`). [I for our unit]
- IRQ type, filter or wakeup setup: these cannot stop DAT from changing. [I]

## omnipha #188 is not a second failure report
Its text ends "Physical press pending owner" (`status-details.md:25`, `STATUS.md:26`). Its audit matched the wiring; nobody pressed a key. It is no evidence that the keys fail on mainline. [V]

## Ranked causes
1. **The signal path between switch and pad is broken**, for example a flex or connector unseated or damaged, or a faulty switch. Whether the working power key shares that path is not established. [I] Support: wiring is identical to stock, and Vol Down + Power did nothing during the 2026-12-23 hang, before the battery was disconnected (memory `p3s-hang-recovery.md`). That combo should act below Linux [A], but the failure could have other causes. Ask the owner: had the phone been opened before that, and did Vol Up (long press) work for the bootloader unlock on this unit?
2. **The test missed the press** (sampling did not overlap the hold). [A] The check below removes this.
3. **Something unknown gates the pad input** that stock undoes (for example pad retention). [A] Low: stock DT shows nothing of the kind.

## Checks before building (in this order)
**1. No kernel involved (decisive).** Power the phone off. Hold Vol Up + Vol Down and plug in USB to the PC (combo: `07-verification.md:84`). A failure does not say which of the two keys is dead.
- Download mode appears (`lsusb` shows Samsung `04e8:685d` [A]): the keys are wired and working, cause 1 is out.
- It only charges or boots: hardware. Check the side-key flex.

**2. Live level on Linux (root, read-only).** This repeats today's measurement, so it only rules out a missed press; check 1 is the discriminator. Start this, then hold each key for 3 s:
```
for i in $(seq 100); do grep -E 'Volume (Up|Down)' /sys/kernel/debug/gpio; sleep 0.2; done
```
Released: `in hi`. Pressed: `in lo`.

Register view through pinctrl debugfs (our `pinctrl-samsung.c:287-303` prints each field; omnipha read `CON(0xf) DAT(0x1)` here):
```
grep -E 'gpa0-[34]\b' /sys/kernel/debug/pinctrl/14ec0000.pinctrl*/pins
```
Expect `CON(0xf)`; `DAT` goes 0x1 to 0x0 while pressed.

The raw words, only if `/dev/mem` is available (not checked): `0x14ec0004` bit 3 = up, bit 4 = down; `0x14ec0000` bits [19:12] = 0xff.

## If check 1 passes but check 2 stays high
Then cause 3 is real. Next step would be to read the same two words under stock Android (needs root) while pressing, and compare CON/PUD/DRV. Do not change the DT on a guess.

## Not checked
- S2MPS23 `STATUS1` (0x0E) may show the manual-reset (MRB) input, which might be Vol Down. Only the `PWRON` bit is defined in the vendor header and the MRB wiring is unknown, so I do not offer it as a check.
- Schematic or flex layout of the side keys.
- FlopKernel tree (the exy2100 tree was enough).
- Commons was unreachable (no tool in this session).
