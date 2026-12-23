# 37. USB PD: read source capabilities, request a 9 V contract (`pd-request`, merged2)

**Nothing here was run on the phone.** No ssh, adb or flashing. Code was compiled only; the debugfs files have never executed.

## Outputs

| File | Note |
|---|---|
| branch `pd-request` (worktree `src/wt-pd`, commit `8c5e245a6`, on top of merged-1 `4a8ffe44b`); also on <build-host> | |
| `out/boot-v103-merged2-hs.img` | sha256 `13ec7a3c5f9b1d63fdc972f04670f9085bb3c6d4de73b8ef5ee225c6fcb4ca5f` |
| `out/modules-v103-merged2.tar.xz` (22 modules) | line in `out/SHA256SUMS` |
| `out/extmods-merged2/p3s_dp.ko` (not in SHA256SUMS) | `4613daddf71eb6cd3d63cd4813efd8ee8e35b0128067dafb98a6c22feaccc159` |
| `out/extmods-merged2/p3s_dpkms.ko` (not in SHA256SUMS) | `e823304e031168cd624ca1668874c0cf95c531c61a316de49e70f34ea67254ff`; both built from unmodified copies in <build-host> `dp-merged2/` |

Build: <build-host> `build/v103-merged2-hs/build-merged.sh -hs exynos2100-p3s-hs` (the merged1 script with names and source dir changed, so same config and command line). `BUILD_OK`, all config checks pass, 0 warnings in kernel and modules (the display modules: `p3s_dpkms` with `W=1`; the two changed drivers were not built with `W=1`, and no checkpatch/sparse run). Image packed as artifact 11/36; `avbtool verify_image` pass, `unpack_bootimg` payloads equal, Image and tarball sha256 equal to <build-host>, `sha256sum -c` all OK.

## Findings (vendor source)

`V:` = https://github.com/exy2100/android_kernel_samsung_universal2100 at `34237952ad8c476c274856c997f7c6e4e92a9946` (branch `lineage-23.2`; a community copy of Samsung's kernel, not a Samsung release).

- Opcodes, `V:include/linux/usb/typec/maxim/max77705.h:558-560`: `0x30` CURRENT_SRCCAP, `0x32` SRCCAP_REQUEST (also `0x31` GET_SRCCAP, `0x3A` APDO request, `0x3C` SET_PPS; unused here).
- Read: after PS_RDY as sink the driver sends `0x30` with no data (`V:drivers/usb/typec/maxim/max77705_pd.c:1033`, called from the PSRDY handler at `:1492`). Reply (`:813-900`): byte 1 bits 2:0 = number of PDOs, bits 5:3 = selected position; then 4 bytes per PDO, little endian. Battery PDOs are not counted in the vendor's own numbering.
- Request (`:134-170`): `0x32` with one byte, the PDO position. **No operating current is sent**; the firmware composes the RDO (inference). Reply byte (`:172-200`): `00` sent, `FE` SinkTxNg, `FF` not ready; vendor retries on FE/FF (`:351`).
- PPS/APDO use separate opcodes and a charge pump path (PCA9468). Not ported.
- Accept range (`:779`, `V:include/linux/battery/sec_pd.h:27-28`): fixed/variable PDOs, 5000 to 9000 mV.
- Input current order (`V:drivers/battery/common/sec_battery.c:505-535`): before the request, limit input to the smaller of the old and new PDO currents.
- Power cap (`sec_battery.c:6372-6386`): each PDO's current is reduced so V x I <= `pd_charging_charge_power`, then to `max_input_current`. Stock p3s DT (decompiled r22, session scratchpad `p3s_r22.dts:130-193`): 15000 mW, 3000 mA, `max_input_voltage` 9000 mV, float 4400 mV, `max_charging_current` 3150 mA. So stock's PD input limit at 9 V is 1666 mA.
- Charger input limit (`V:drivers/battery/charger/max77705_charger/max77705_charger.c:601-625`): CNFG_09 = mA/25 - 1, max 3200.
- On a voltage change the vendor writes **no voltage-specific charger register**. VCHGIN regulation is set to 4.6 V for any wired cable (`:975-985`, `:1623`), not per contract voltage; not ported (we stay at 4.5 V, its no-cable value). VBYPSET stays 5 V (boost/OTG). Vendor AICL has a 300 mA floor (`:2085-2105`, `MINIMUM_INPUT_CURRENT`).
- VBUS: no voltage register in the charger block; the USB-C block has a 4-bit range code, `USBC_STATUS1` bits 7:4 (`max77705.h:135`; codes in `V:include/linux/usb/typec/maxim/max77705-muic.h:52-63`).
- CHGIN absolute maximum: **not established**. I found no public datasheet and did not find a value in the vendor headers. Support for 9 V rests on stock using 9 V on this phone (DT above).
- AUTOIBUS: the vendor sets `0x57` = `01` ("auto off, manual on", `max77705_pd.c:430-445`) before writing CHGIN limits, so the firmware does not set them itself. This driver already sends `57 01` at init. So the firmware should not rewrite the input limit on a new contract (not tested).
- Sink capabilities: the vendor sends `0x2E` at init (`max77705_usbc.c:1977`); this driver does not.
- Other ports: unboundsrv sends `0x30` from userspace at runtime on this phone (`scripts/phone/p3s-usbc-recover`, `scripts/max77705-mailbox.py`; artifact 23). I saw no use of `0x32` there. The t2s port (S20+, a different phone; session scratchpad `t2s-clone/kernel/drivers/max77705-muic/t2s_max77705_muic.c`) uses `0x31` then `0x32` with one position byte, retries once after 300 ms on FE/FF, sends `0x2E` sink capabilities at init, and picks a PDO automatically up to 15 V. Only its command sequence was used as a cross-check; its limits were not. I did not establish that it was verified to work.
- AICL: the p3s charger node (`charger@69`) has **no interrupt**, so the driver's AICL handler never runs on this phone, with or without the floor fix. Only the charger's own VCHGIN input regulation reacts to a sagging supply (inference).

## The two debugfs files (`/sys/kernel/debug/max77705-typec/`)

**`srccap`** (0400). Sends opcode `0x30` only. Also reads CC/PD/BC status, `USBC_STATUS1`, and the charger's input limit. Prints each PDO (type, voltage, current, raw), `pdos`, `selected`, `vbus_adc` (a range), `input_current_limit_ua`. Returns "No data available" unless sink with PS_RDY. It reads the mailbox "current source capabilities"; it does not send a PD message to the charger (inference from the opcode names; `0x31` is the one that asks).

**`pd_request`** (0200). Write a PDO position. It re-reads `0x30`, checks, sets the charger ceiling, lowers the input limit if higher, sends `32 <pos>`, then polls `0x30` for up to 2 s until that position is selected with PS_RDY, and logs position, VBUS range and input limit (`dmesg | grep "pd:"`). Errors: `-ENODEV` not sink / no contract / no charger driver; `-EINVAL` bad position; `-EOPNOTSUPP` non-fixed or battery PDO at or before it; `-ERANGE` outside 5-9 V or under 500 mA; `-EAGAIN` firmware said FE/FF; `-EIO` other rejection; `-ETIMEDOUT` no response or contract did not change. Writing the already selected position does nothing. No automatic retry, no automatic selection; nothing is requested unless this file is written.

Both disable the typec IRQ while waiting, because `UIC_INT` is clear-on-read and the IRQ thread reads it; status is re-synced afterwards.

## Limits enforced in code

- Request: fixed PDO only, 5000-9000 mV, sink with PS_RDY and a current fixed PDO.
- Before the request: input limit <= min(target PDO current, 3000 mA, 15 W / V). Never raised automatically. Unlike the vendor, the old PDO's current is not part of the minimum.
- While the charger has a >5 V ceiling: **any** write to `input_current_limit` is clamped to 15 W / V (1650 mA after the 25 mA step at 9 V), and an existing higher setting is lowered. The ceiling returns to 5 V on a successful 5 V request or when the port stops being sink (detach). After a failed request it stays at the higher value (conservative).
- Not limited: `constant_charge_current` (up to 3.2 A, unchanged), temperature (**no JEITA, no thermal throttling in this kernel**).

## Other changes in the branch

- Input limit setter was one 25 mA step high (wrote mA/25 instead of mA/25 - 1). Fixed, so a written value now reads back as written.
- AICL loop could decrement code 0 and wrap to 0x7F, the maximum. It now stops at 300 mA and takes a lock against concurrent writes. Behaviour change: AICL no longer goes below 300 mA.
- New read-only `voltage_max` on the charger power supply (the ceiling).
- `TYPEC_MAX77705` now `depends on POWER_SUPPLY`.
- DTS `linux,cma`: `alignment = <0x00 0x400000>`. (`reserved-memory.yaml` comes from the external dt-schema and is not in this tree, so the binding text was not checked; the code that printed the error decides.) This kernel requires `#address-cells` (2) words for `alignment` and `#size-cells` for `size` (`drivers/of/of_reserved_mem.c`, `__reserved_mem_alloc_size`). Verified in the built DTB only.

## Verbatim versus inferred

From vendor: opcode numbers, data lengths, reply layout, result codes, 5-9 V, 15 W / 3 A, the idea of lowering before the request (the vendor uses min(old, new); I use the new PDO only), CHGIN_LIM encoding, VBUS ADC field, 300 mA value.
Mine or inferred: the mailbox wait (IRQ disabled, poll `UIC_INT`, read 32-2 = 30 bytes); no retry; 2 s + 300 ms wait; the 500 mA minimum; applying the 15 W cap inside the charger driver (vendor does it in battery policy); the AICL floor is implemented as a simple stop, not the vendor's slow-charging logic; that the firmware's RDO asks for a current the charger offers.

## On-phone test (lead)

0. Keep the rollback pair ready (`out/boot-v103-merged1-hs.img` or the `extdisp-wd` pair, with their modules) and check the owner can reach download mode. merged2 has merged-1's untested changes plus this one, and **CMA now actually moves** to about `0xac000000` (the v103-merged1 boot used the auto pool at `0xf6000000`): artifact 36 risk 1 applies for the first time.
1. Flash as artifact 36 describes, with the merged2 image, tarball and `extmods-merged2`. Check: boots, storage and gadget work, no `reserved mem` error, `CmaTotal` 65536 kB, charging as before on 5 V.
2. Unmodified state on the PD charger: `cat .../srccap`. **Report the whole output before anything else.** Check: PDO list matches the charger's label, `selected 1`, `vbus_adc` 4.5-5.5V, and `state` still updates on unplug/replug.
3. **Only with the owner present**, battery roughly 20-70 %, phone cool, out of any case, on a genuine PD charger and good cable, directly (no dock or hub). Leave `constant_charge_current` at its default for the first request. Note battery `current_now`, `voltage_now`, `temp`, `health`.
4. `echo <position of the 9000 mV fixed PDO> > .../pd_request; echo $?; dmesg | tail -20; cat .../srccap`.
   Expect: success, `vbus_adc` 8.5-9.5V (7.5-8.5V is a low range worth reporting), input limit unchanged if it was 900 mA.
   If `-EAGAIN`, wait a few seconds and try once more. If rejected or nothing changes, report; a likely cause to investigate is the missing `0x2E` sink capabilities (guess).
5. Watch for 10 minutes, every 30 s: VBUS range, `online`, `status`, `health`, battery current and voltage, battery temperature and SoC thermal zones. Then raise in steps with a few minutes each: `input_current_limit` 1200000, 1650000; `constant_charge_current` 1500000, then 2000000. I would not go higher in this round.
6. Back to 5 V: `echo 1 > .../pd_request`, or unplug. Afterwards restore `constant_charge_current` 900000 and check the input limit (it is not restored automatically).
7. After returning to 5 V, after a replug and after a reboot (unplug first), confirm `selected 1` and `vbus_adc` 4.5-5.5V before raising any limit. The ceiling only tracks requests made through `pd_request`.

**Stop (unplug first, then report)** if: battery temperature above 42 C or climbing fast (my threshold, not from vendor); charger health `Over voltage`; `vbus_adc` at 9.5 V or above; battery voltage above 4.40 V; repeated plug/unplug messages; `input_current_limit` changing by itself after the request; `USBC reset` in dmesg; `online 0` while plugged; storage, USB or Wi-Fi errors; swelling, smell, unusual heat at the port. A hung mailbox or odd port state: unplug, then reboot.

## Remaining risks

1. The firmware behaviour on `0x32` with no vendor-side setup is untested. The vendor driver also configures things this driver does not (for example sink capabilities `0x2E`, not sent); the firmware may reject or ignore the request.
2. The sink should draw little during a voltage transition. As in vendor code, we only limit to the lower of the two currents; the hardware handles the rest.
3. The firmware or charger may renegotiate on its own (new capabilities, reset). The ceiling then stays at the last requested value; a move to a *higher* voltage that this code did not request would not be capped (no sign the firmware does that: it sits at 5 V today).
4. Suspend/resume, charger hot-swap and reboot with a 9 V contract are untested. Whether the bootloader or a reboot keeps 9 V is unknown; if it does, the kernel's ceiling starts at 5 V and caps nothing. Unplug before rebooting.
5. No temperature-based charge control. Do not leave the phone unattended at 9 V or at raised charge currents.
6. `srccap` and `pd_request` hold the typec IRQ off for up to about 3 s.
