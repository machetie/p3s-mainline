# SM-G998B (p3s) hardware status

Updated 2026-12-23 from notes, not from a phone check. "works" = reported in our notes or the lead's status.
Full matrix and roadmap: `orchestration/artifacts/65-hardware-matrix.md` (**65**). Numbers below are artifacts.
Update the line when a function changes.

| Function | Status | Artifact |
|---|---|---|
| Boot, UFS storage | works | 16, 28, 65 |
| USB 2.0 host and gadget | works | 33, 65 |
| USB 3 SuperSpeed | missing | 65 |
| USB-C PD 9 V charging, moisture reset | works | 37, 43 |
| Battery gauge | works | 65 |
| 25 W fast charge (PCA9468) | missing | 65 |
| Wireless charging | missing (untested) | 65 |
| Reverse wireless charging | missing | 65 |
| Power key | works (unverified on our unit) | 65 (A3) |
| Volume keys | partial: enabled, unverified | 65 (A3) |
| Cover detection (hall) | missing | 65 (A1) |
| RTC | partial: enabled, unverified | 65 (A3) |
| Watchdog | works | 25 |
| CPU idle | works | 31, 42 |
| CPU frequency and thermal | works (cpufreq is a module: confirm it loads) | 63, 65 (A3) |
| Board thermistors | missing | 65 |
| Memory clock scaling | partial: experimental module | 62 |
| Phone panel | partial: simpledrm and backlight; no vblank, 120 Hz, DPMS, AOD | 52, 61 |
| Touchscreen | works | 65 |
| S Pen | missing | 65 |
| DisplayPort video | works | 56, 60 |
| DisplayPort audio | missing | 55, 65 |
| GPU (GLES) | partial: capped at 130 MHz | 22 |
| GPU Vulkan | missing | 65 |
| Video codec (MFC), JPEG, NPU | missing | 65 |
| Wi-Fi | works | 17, 65 |
| Bluetooth | missing | 64, 65 (A2) |
| Loudspeaker, earpiece | missing (amps probe only) | 55, 65 |
| Microphones | missing | 65 |
| USB audio | partial: kernel ready, userspace per note | 55 |
| Haptics | missing | 65 |
| Ambient light sensor (rear) | partial: enabled, unverified | 65 (A3) |
| Accelerometer, gyro, compass, barometer, proximity | missing | 57, 65 |
| Grip (SAR) sensor | missing | 65 |
| GNSS | missing | 65 |
| Mobile data, SMS | missing | 57, 65 |
| Voice calls | missing | 65 |
| Cameras (all), OIS, autofocus | missing | 65 |
| Laser autofocus | missing | 65 |
| Flash / torch | missing | 65 |
| NFC | missing | 65 |
| Secure element | missing (not feasible) | 65 |
| Fingerprint | missing (not feasible) | 65 |
| UWB | missing (not feasible) | 65 |
| Suspend / resume | missing | 57, 65 |
