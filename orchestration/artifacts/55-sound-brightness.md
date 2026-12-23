# 55. Brightness and sound under Denial

2026-12-23. Nothing was run on the phone. Labels: [V] verified in source, repo database or
project file; [I] inferred; [A] assumed.

Source: https://github.com/denialwm/denial at
[b6e73218](https://github.com/denialwm/denial/tree/b6e73218). [I] that the 0.7.7 package
matches it (the log strings you quoted are in it). Paths below are relative to that repo;
`sc/` = `compositor/system-controls/src/system_controls/`.
Permalinks for the load-bearing lines: [candidates and pairing](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/compositor/system-controls/src/system_controls/brightness.rs#L571-L671),
[provider order](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/compositor/system-controls/src/system_controls/brightness.rs#L79-L100), [backlight write](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/compositor/system-controls/src/system_controls/brightness.rs#L461-L495),
[DDC matching](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/compositor/system-controls/src/system_controls/brightness.rs#L901-L956), [audio connect](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/compositor/system-controls/src/system_controls/audio.rs#L470-L489),
[audio retry](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/compositor/system-controls/src/system_controls/audio.rs#L1964-L1972), [session target](https://github.com/denialwm/denial/blob/b6e73218cd08fccec245b500f27d2e156e3f0633/packaging/denial-session.target).

## Brightness

- [V] Candidates: every `/sys/class/backlight/*` with `max_brightness` > 0 and a `device`
  link (`sc/brightness.rs:601-624`).
- [V] Connectors: only *connected* `eDP-`, `LVDS-`, `DSI-` entries of `/sys/class/drm`
  (`sc/brightness.rs:571-579`, `625-645`). Pairing is by device-path ancestry; with one such
  connector and one backlight it pairs them anyway (`646-671`).
- [V] So `Unknown-1` can never match. `outputs=0` follows. No config key, environment
  variable or udev rule is read for this.
- [V] Writes: sysfs `brightness` directly; logind `SetBrightness` only on permission denied
  (`sc/brightness.rs:461-495`, `517-546`). As root the direct write is used.
- [V] Fix: simpledrm must report DSI (it hard-codes Unknown, `simpledrm.c:869-870`;
  built in). Ticket: `staging/brightness/TICKET-simpledrm-dsi.md`. **No userspace fix for
  the slider exists on the packaged build.** [I] The other way is a patched `deniald`
  (accept `Unknown-`), which means maintaining our own package.
- Interim: `staging/brightness/p3s-brightness` sets the panel from a terminal. Not wired to
  the slider.

### External monitor (DDC/CI)

- [V] Denial can dim monitors through libddcutil (`ddcutil` is a hard dependency). It is
  tried only for outputs without a kernel backlight (`sc/brightness.rs:79-100`), and matches
  a display to a connector by the connector's `ddc` link to `i2c-N`, else by unique EDID
  (`901-956`).
- [V] A grep of `dp/p3s_dpkms/drv.c` for i2c/aux finds no adapter; EDID comes from a
  backend `get_edid` op (`drv.c:418`). AUX transfer code is in `dp/p3s_dp/p3s_dp.c`
  (`aux_xfer`, from line 803).
- [I] Needed: I2C-over-AUX (with middle-of-transaction) exposed as an i2c adapter. Either
  register a `drm_dp_aux` (needs the DP display helper, which is select-only, so an
  out-of-tree module cannot switch it on by itself; no `DRM_DISPLAY_DP_HELPER` line in
  build/v103-extdisp/.config), or register a plain `i2c_adapter` in the module. Link it
  with `drm_connector_init_with_ddc` (Denial's first-choice match; unique EDID is the
  fallback). `I2C_CHARDEV=y` in that config, so `/dev/i2c-N` follows.
- [A] That this monitor answers DDC/CI. Check with `ddcutil detect` once the adapter exists.
- [I] If libddcutil fails to initialise, Denial stops trying for that session (`sc/brightness.rs:1127-1145`).

## Sound

### What the volume controls need

- [V] Denial speaks the PulseAudio protocol through `libpulse` (`sc/audio.rs:470-489`). It
  connects when a request arrives and retries on the next one (`1964-1972`).
- [V] Arch Linux ARM `extra` has (aarch64): pipewire, pipewire-audio, pipewire-pulse
  1:1.6.12-1, wireplumber 0.5.21-1, rtkit 0.14-2, libpulse 17.0, alsa-utils 1.2.16-1,
  bluez/bluez-utils 5.88-1; `core`: usbutils, util-linux (ships `rfkill`, there is no
  `rfkill` package). The BlueZ and ALSA plugins are in pipewire-audio.
  Database: http://mirror.archlinuxarm.org/aarch64/extra/extra.db
- [V] `pipewire.{socket,service}` and `pipewire-pulse.{socket,service}` carry
  `ConditionUser=!root`. Our session is root, so they are skipped. `wireplumber.service`
  `BindsTo=pipewire.service`, which [I] is why it is enabled but not running.
  `systemd.unit(5)`: an empty condition assignment resets all conditions.
- [V] `denial-session` requires `denial-session.target` to exist when a user manager
  answers; the target pulls in no audio units (`packaging/denial-session.target`,
  `packaging/arch/denial-session`). Socket enablement is what starts audio.
- [I] pipewire-pulse is only an optdepend of denial (`packaging/arch/PKGBUILD:58`); check
  it is installed.
- Fix: drop-ins in `staging/sound/dropins/`. [I] This makes the volume UI work, with a dummy
  sink while no card exists, and PipeWire runs correctly as root (unproven until step 6). It does not produce sound.

### Routes to real output, cheapest first

1. **USB audio: dongle, USB DAC, or speakers/headphones on the monitor's hub.** Effort:
   minutes, no kernel work. [V] `CONFIG_SND_USB_AUDIO=y`. [V] The hub already enumerates
   for touch in desk mode, so USB host works there. [A] A dongle must be a digital (USB
   class) one; passive analog USB-C adapters are unlikely to work. [A] Phone mode: needs
   the port in host role with a dongle plugged in; untested. [A] The monitor may or may not
   expose its own USB audio function; probe with `lsusb`.
2. **Bluetooth audio.** Effort: hours. [V] In the source tree and build/v103-extdisp/.config ([I] for the running kernel): DT has the BCM4389 node on `serial_1`, `BT=y`,
   `BT_HCIUART_BCM=y`; firmware `BCM.samsung,p3s.hcd` was prepared (artifact 17). The t2s project
   reports A2DP working on the 2100 (artifact 03, line 146; claim). Omnipha
   reports `hci0` and scanning, A2DP unproven on p3s (artifacts 03, 50; claim). Check:
   `/sys/class/bluetooth/hci0`, firmware loaded in dmesg, `rfkill`, `bluetoothctl show`,
   then pair. Wi-Fi/BT coexistence [A] unknown. Works in both modes without the port.
3. **DisplayPort audio to the monitor.** Effort: large. [V] The vendor DP driver only
   *configures* audio (SDP/infoframe, DMA request) through an exported
   `displayport_audio_config` called from outside (`displayport_drv.c:2475-2529`).
   [V] The stock DT overlay wires DP sound as its own DAI link, CPU
   `displayport_adma`, platform `dp_dma0/1` (decompiled p3s DT, lines 2700-2713).
   **Open:** whether that DMA path needs the ABOX DSP. The node definitions are in the base
   DT, which was not read; the names suggest a dedicated DMA ([A]). Read those nodes before
   ruling it in or out. Either way it needs an audio DMA driver, an ALSA/ASoC card and the
   DP side. [V] There is also a BIST tone path (`2531`): tests the link, plays no user audio.
4. **Phone speakers/earpiece via ABOX.** Effort: largest, outcome uncertain. See
   `orchestration/artifacts/50-exynos-os-projects.md` (conflicting claims about whether
   the DSP can be started). Not designed here.

## Runbook (on the phone, as root over ssh)

Brightness, now (optional):

1. Probe: `ls /sys/class/backlight; ls /sys/class/drm; cat /sys/class/drm/card*-Unknown-1/status`
   Expect exactly `s6e3had-backlight`, a `card*-Unknown-1`, `connected`. Read-only.
2. Copy `staging/brightness/p3s-brightness` to `/usr/local/bin/`. `p3s-brightness` prints
   about `50%`; `p3s-brightness 20` dims. Undo: `p3s-brightness 50`, delete the file.
3. Kernel fix: give the ticket to a kernel worker. Before booting that image, apply
   `p3s-denial-run.snippet` to `/usr/local/bin/p3s-denial-run` (keep a `.bak`) and add
   `outputs.conf.snippet` to the installed outputs.conf (`denial-session --print-output-config`
   shows the live one; find the source file under /etc/denial or /root/.config/denial).
   Expect after boot: log line `outputs=1`, slider works. Undo: previous boot image, restore
   the `.bak`.

Sound:

4. Copy `staging/sound/probe.sh` over and run `sh probe.sh > probe.txt`. Read-only.
   Expect now: `pipewire.*` "Condition: ... ConditionUser=!root was not met", `pactl`
   connection refused or missing, `no soundcards`.
5. Install what is missing: `pacman -S --needed pipewire pipewire-audio pipewire-pulse
   wireplumber rtkit libpulse alsa-utils usbutils`. Note which were new. Undo:
   `pacman -Rs <the new ones only>`. If the databases are stale, stop and ask before a full
   `-Syu` (it can move the pinned Denial packages).
6. From the repo: `scp -r staging/sound/dropins/*.d root@PHONE:/root/.config/systemd/user/`
   (create that directory first). Then on the phone:
   `export XDG_RUNTIME_DIR=/run/user/0; systemctl --user daemon-reload;
   systemctl --user enable --now pipewire.socket pipewire-pulse.socket;
   systemctl --user enable wireplumber.service; pactl info`
   Expect `Server Name: PulseAudio (on PipeWire 1.6.12)`. Then
   `systemctl --user is-active wireplumber` says `active`.
   Undo: `systemctl --user disable --now pipewire.socket pipewire-pulse.socket;
   systemctl --user stop pipewire-pulse pipewire wireplumber;` remove the four `*.d`
   directories; `daemon-reload`.
7. Move Denial's volume slider; `pactl get-sink-volume @DEFAULT_SINK@` follows. No new
   `native audio connection failed` after this point. If it still fails, compare
   `tr '\0' '\n' </proc/$(pidof deniald)/environ | grep -E '^(XDG_RUNTIME_DIR|PULSE_)'`
   with `/run/user/0`.
8. USB audio: plug the device in (desk: monitor hub). `cat /proc/asound/cards` lists it,
   `pactl list short sinks` shows an `alsa_output.usb-...` sink. At low volume,
   `pactl set-default-sink <that name>; paplay /usr/share/sounds/alsa/Front_Center.wav`
   is audible. Undo: unplug.
9. Bluetooth, if step 4 shows `hci0` and the firmware: `pacman -S --needed bluez bluez-utils;
   systemctl enable --now bluetooth; bluetoothctl show` (expect `Powered: yes`), then
   `bluetoothctl` -> `scan on`, `pair`, `trust`, `connect <MAC>`; a `bluez_output` sink
   appears. Undo: `remove <MAC>; systemctl disable --now bluetooth`. If `hci0` is absent,
   keep the dmesg lines from step 4 and stop.
