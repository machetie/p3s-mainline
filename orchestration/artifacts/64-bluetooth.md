# 64. Bluetooth (BCM4389C1 on UART) does not come up, merged5

Labels: [V] verified in source or build output, [I] inferred, [A] assumed. Nothing was run on the phone.
Source paths are relative to `src/wt-water` (07f5db54a) unless stated.

## Short answer
- The reported log cannot be complete [I]. `bcm_get_resources` requests `vbat` then `vddio` (hci_bcm.c:1138-1141),
  `_regulator_bulk_get` takes them one by one (regulator/core.c:5338) and each missing one warns (core.c:2458). Only `vbat`
  was reported, yet hci0 exists, so a `vddio` line should be there too. Get the whole unfiltered `dmesg` first.
- "hci0 in sysfs, not in the mgmt index list" most likely means: setup ran and **failed**, so `HCI_SETUP` is still set [V mechanism, I diagnosis].
- `drivers/bluetooth`, `net/bluetooth`, `samsung_tty`, `clk-exynos2100`, `exynos-usi` are unchanged from omnipha `main` c3f0fc2bf, and the
  DT nodes `serial_1` (with `bluetooth`), `usi_uart_bt` (dts and dtsi), `uart1_bus` and the three BT pinctrl groups are textually identical [V],
  where the project reports hci0 up in 2.6 s, 3 Mbps, UART_BT 200 MHz, address aa:bb:cc:dd:ee:11
  (`src/omnipha-linux/docs/p3s-acceptance-matrix.md:23`, self-reported [A]). So the wiring is unlikely to be at fault.
- One verified difference from that setup: **our merged5 initramfs has an empty `/lib/firmware/brcm`** (`cpio.list`: dirs only, no .hcd) [V].
  hci_bcm is built in and probes at boot, so the patch file in the Arch root filesystem is most likely not there yet [I].
  omnipha's `init` copies the .hcd from its initramfs into the rootfs (`p3s-rescue/initramfs/init`, `_synced_fw` loop) [V].

Note: the task cites `wt-extdisp` lines 605-634; merged5 builds from `wt-water`, where the node is at `exynos2100-p3s.dts:632-648`.

## 1. Which state gives these symptoms
- `hci_register_dev` sets `HCI_SETUP` and queues `power_on` (hci_core.c:2616, 2650) [V].
- The index list skips `HCI_SETUP`, `HCI_CONFIG`, user channel, raw, and unconfigured (mgmt.c:456-471) [V].
- `hci_power_on` returns early on error and does **not** clear `HCI_SETUP` (hci_core.c:923-928, 946) [V]. A failed setup hides hci0 for good, with sysfs and rfkill still present.
- Any mgmt command to that index returns "Invalid Index" (hci_sock.c:1694-1699) [V], so `btmgmt power on` / `btmgmt --index 0 info` cannot help.
  The legacy ioctl `HCIDEVUP` does: it flushes `req_workqueue`, then runs setup again (hci_core.c:439-485, hci_sync.c:5273) [V].
- Setup chain: `hci_uart_setup` (hci_serdev.c:178-214): 115200, then `bcm_set_baudrate` (vendor 0xfc18, to 3000000), then `bcm_setup` -> `btbcm_initialize` -> reset [V].

| State | Lines it prints | Verdict |
|---|---|---|
| Chip silent (BT_EN, pins, CTS/RTS, clock) | `command 0x.... tx timeout`, `BCM: failed to write update baudrate (-110)`, `Failed to set baudrate`, `BCM: Reset failed (-110)` | Cannot be silent [V]. Possible if the excerpt is partial |
| Baud switch accepted, then nothing at 3M | no baudrate error, then `BCM: Reset failed (-110)` | same |
| Success without patch file (`btbcm_initialize` returns 0, btbcm.c:685-693; `bcm_setup` then returns 0) | `BCM: chip id`, `BCM: features`, `BCM (...) build`, `BCM: firmware Patch file not found, tried:` | hci0 would be listed, unless the next row |
| Default address -> unconfigured | `BCM: Using default device address` | Very unlikely: aa:bb:cc:dd:ee:11 looks like the BCM4389 default [I] but is not in btbcm's list (btbcm.c:24-33), so it is accepted as valid [V]. `btmgmt config` would list it |
| Setup still running / blocked | nothing | No untimed wait found: `__hci_cmd_sync_sk` is bounded (hci_sync.c:178; setup commands use 10 s), set_termios has no loop seen. Least likely. A hung-task report after 120 s would not match a BT grep |
| rfkill | none | Ruled out: ignored during `HCI_SETUP` (hci_sync.c:5404-5410) [V] |
| Waiting on GPIO/clock/regulator | probe defer, no hci0 | Ruled out: hci0 is registered after resources and `bcm_open` (hci_serdev.c:317-372) [V] |
| `bcm_open` fails | no hci0 | Ruled out [V] |
| Runtime suspend before setup | - | Ruled out: bcm runtime PM is enabled only at the end of `bcm_setup` (`bcm_request_irq`) [V] |
| Autobaud | - | Not set in DT [V] |

## 2. DT against binding and vendor
Booted DTB `exynos2100-p3s-hs.dtb` (decompiled from `build/v103-merged5-hs`) has the same node [V]. The binding is
`Documentation/devicetree/bindings/net/bluetooth/brcm,bluetooth.yaml` (`net/broadcom-bluetooth.yaml` does not exist) [V]:
`brcm,bcm4349-bt` is listed, no 4389 string; only `compatible` is required (no supplies or clocks, conditionally or otherwise; `reset-gpios`
is forbidden for this compatible); `shutdown-gpios` is BT_REG_ON. `host-wakeup-gpios` is **deprecated** in favour of `interrupts` with
`interrupt-names = "host-wakeup"`. The driver still accepts the GPIO, so this is not a cause. `dt_binding_check`/`dtbs_check` were not run.

| Property | Ours | Note |
|---|---|---|
| compatible | `brcm,bcm4349-bt` | Not `bcm4389-bt`: hci_bcm has no 4389 entry, do not change the string alone [V]. Selects `bcm43438_device_data`: only `drive_rts_on_open` (early set_baudrate on, no autobaud limit) [V] |
| max-speed | 3000000 | vendor `libbt_vndcfg.txt` target 3000000 (artifact 59) |
| shutdown-gpios | gpm8-0 high | vendor BT_EN, same [A, artifact 59] |
| device-wakeup-gpios | gpp14-0 high | pin [A, artifact 59]; vendor `bcm43xx.c:92-98` drives wake 1, en 1, `msleep(100)` [V, fetched]; mainline does en, wake, 100 ms |
| host-wakeup-gpios | gpa2-3 high, pull-down | pin [A, artifact 59]; vendor IRQ is rising edge (`bcm43xx.c:260`) [V]; used only after setup |
| interrupt-names | none | `of_irq_get_byname` fails, then the GPIO is used (hci_bcm.c get_resources) [I] |
| clocks `lpo`/`txco` | none | optional; vendor driver sets no clock [I] |
| vbat / vddio | none | dummy regulators, harmless |
| UART node | serial_1 `10840000`, `uart-has-rtscts`, `uart1_bus` gpq0-0..3, `samsung,clkreq-on`, no DMA | vendor `BT_UPORT 1` [V]; `bcm_open` requires flow control [V] |

Firmware name: no BCM4389 entry seen in `bcm_uart_subver_table`, so hw name is `BCM` and the tries are `brcm/BCM.samsung,p3s.hcd`, then `brcm/BCM.hcd`
(btbcm.c:645-668; board = root compatible `samsung,p3s`) [V]. The installed name is right; no symlink needed. The two `BCM-xxxx` files are USB names.
The file must be the copy with the 11-byte header removed (artifact 17).

## 3. Causes, ranked, and patches (`patches/bluetooth/`)
None is a proven fix. Apply only on the observation named.
1. **Setup failed at boot; lines not in the excerpt** (most likely [I]). Cause depends on the first error line (table above).
   - `0xfc18` itself times out: chip not answering at 115200. Check GPIO levels, UART tx/rx/CTS counters, clock. No patch yet.
   - `0xfc18` passes, later commands time out: `0001-DIAG-p3s-bt-115200.patch` (drop `max-speed`; bcm_proto has no `oper_speed`, so no baud change [V]). Then check the UART_BT clock rate.
2. **Patch file missing at boot** (verified difference from omnipha; near certain to happen [I]). By itself it **cannot** hide hci0, because setup
   returns 0 [V]. It can only matter if a later init command fails on the unpatched ROM firmware [A]; that would log an opcode error or timeout.
   Fix anyway: `0003-firmware-builtin.config`. Retry without a rebuild by rebinding (step 9).
3. **Unconfigured**: ruled out by code for the address above; only relevant if step 2 lists hci0. Separately, once BT works, set a per-unit
   address (`btmgmt public-addr`, value from Samsung's efs, not committed), since aa:bb:cc:dd:ee:11 is probably shared by all units [I].
4. **Something blocks without a timeout** (least likely): `0002-DIAG-dynamic-debug.config` (merged5 has no DYNAMIC_DEBUG) [V].

Worktrees: `src/wt-bt` (laptop, branch `bt-diag`, 0001 applied, uncommitted); build host `src/wt-bt-bh` (branch `bt-diag-bh`), `O=build/bt-diag`.
Compile check: `make W=1 exynos/exynos2100-p3s-hs.dtb exynos/exynos2100-p3s.dtb` with 0001 and 0002 builds both DTBs; the only p3s warning seen is
`unit_address_vs_reg` on `s2mps23-keys/button@1` (not from this change). No Image was built. 0003 is untested (needs the private blob at `firmware-private/brcm/`).

## 4. On-phone test list (as root)
Read-only first.
1. `dmesg > /tmp/dmesg.txt; grep -n -i -E 'hci|bluetooth|bcm|serial0|10840000|blocked for more' /tmp/dmesg.txt`
   Expect a `supply vddio` line. Then: timeouts or `failed` = cause 1; `Patch file not found` = cause 2 is present too; truly nothing = cause 4.
   If the buffer wrapped, use `journalctl -k -b`.
2. `btmgmt config` (no index). Expected: 0 unconfigured items (= setup failed or still running). If hci0 is listed = cause 3.
3. Flags and counters, sends nothing to the chip:
   ```
   python3 -c 'import socket,fcntl,struct;s=socket.socket(31,3,1);b=bytearray(92);fcntl.ioctl(s,0x800448d3,b);f=struct.unpack_from("I",b,16)[0];n="err_rx err_tx cmd_tx evt_rx acl_tx acl_rx sco_tx sco_rx byte_rx byte_tx".split();print("flags",hex(f),b[10:16][::-1].hex(":"),dict(zip(n,struct.unpack_from("10I",b,52))))'
   ```
   flags bits: 0x1 UP, 0x2 INIT, 0x4 RUNNING. 0x6 = setup still running or blocked (cause 4 if it stays minutes after boot); 0 = setup ended (cause 1).
   cmd_tx>0, evt_rx=0: chip never answered. evt_rx>0: the link worked at least once. cmd_tx=0: nothing was sent (cause 4).
4. `cat /proc/tty/driver/s3c2410_serial` (root read; it briefly powers any closed Samsung port to read modem lines, serial_core.c `uart_line_info`).
   On line 1 (mmio 0x10840000): tx, rx, fe, brk, `CTS`. tx=0 with cmd_tx>0: bytes stuck (CTS not asserted). rx=0: chip silent. fe>0: baud mismatch.
5. `grep -i -E 'shutdown|wakeup' /sys/kernel/debug/gpio` : shutdown out hi (powered), device-wakeup out hi. shutdown lo after a probe is wrong.
6. `grep . /sys/kernel/debug/clk/*uart_bt*/{clk_rate,clk_enable_count}` (not `clk_summary`, which walks every CMU): omnipha reports 200 MHz; below 48 MHz cannot do 3 Mbps.
7. `ls -l /sys/class/bluetooth/hci0/device /sys/bus/serial/devices/serial0-0/driver; ls /sys/kernel/debug/bluetooth/hci0/`
   (`features`/`manufacturer` present = full init once ran). `grep . /sys/bus/platform/devices/10840000.serial/power/runtime_status`.
8. `ps -eo pid,stat,wchan:40,comm | grep -E ' D|hci0'` ; for a D-state kworker `cat /proc/<pid>/stack`. A D entry in hci code = cause 4; then do NOT run steps 9-10 (they would hang).

**Changes state** from here on. First arm the watchdog and have the user at the phone (artifact 25 and the p3s hang-recovery note).
9. Retry setup with the patch file present and BT_EN power-cycled, `btmon -w /tmp/bt.btsnoop` running in another shell:
   `echo serial0-0 > /sys/bus/serial/drivers/hci_uart_bcm/unbind; sleep 1; echo serial0-0 > /sys/bus/serial/drivers/hci_uart_bcm/bind; sleep 8; dmesg | tail -40`
   Expect `BCM: chip id`, `'brcm/BCM.samsung,p3s.hcd' Patch`, then `btmgmt info` shows hci0. That confirms cause 2 (boot-time firmware).
   Unbind can block if the setup work is stuck.
10. If still hidden: `python3 -c 'import socket,fcntl;fcntl.ioctl(socket.socket(31,3,1),0x400448c9,0)'` then `dmesg | tail -20`; repeat steps 3-4.
    Errno 110 = timeout, 95 = unconfigured, 114 = already up. It blocks while boot setup is still pending. A retry without rebind can fail if the chip stayed at 3 Mbps.
11. Only on a kernel with 0002: `for m in hci_uart hci_core bluetooth btbcm; do echo "module $m +p" > /sys/kernel/debug/dynamic_debug/control; done`
    (built-in module names may differ; else `echo 'file drivers/bluetooth/* +p'`), then repeat step 9.
