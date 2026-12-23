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
| Phone panel | partial: own KMS driver (`dp/p3s_dpkms`) with page flips, screen off/on and GPU scanout; tested 2026-12-23 without a monitor, mostly by logs and registers. Untested: monitor with this one-driver setup in daily use, suspend; no 120 Hz or AOD | 87, `dp/results/panel-s7-ladder-2026-12-23.md` |
| Touchscreen | works | 65 |
| S Pen | out of scope (not pursued) | 65, 88 |
| DisplayPort video | works | 56, 60 |
| DisplayPort audio | missing | 55, 65 |
| GPU (GLES) | partial: 130 MHz without the module; 312 MHz measured with an experimental module (glmark2 off-screen 1272 -> 2403). Devfreq scaling patches built, never booted | 76, 86, 88 |
| GPU Vulkan | missing | 65 |
| Video codec (MFC), JPEG, NPU | missing | 65 |
| Wi-Fi | works | 17, 65 |
| Bluetooth | missing | 64, 65 (A2) |
| Loudspeaker, earpiece | missing (amps probe only) | 55, 65 |
| Microphones | missing | 65 |
| USB audio | partial: kernel ready, userspace per note | 55 |
| Haptics | works (out-of-tree driver `drivers-oot/cs40l25`) | 67, 78 |
| Ambient light sensor (rear) | partial: enabled, unverified | 65 (A3) |
| Accelerometer, gyro, compass, barometer, proximity | missing | 57, 65 |
| Grip (SAR) sensor | missing | 65 |
| GNSS | missing | 65 |
| Mobile data, SMS | out of scope (modem not pursued) | 57, 65, 88 |
| Voice calls | out of scope (modem not pursued) | 65, 88 |
| Cameras (all), OIS, autofocus | missing | 65 |
| Laser autofocus | missing | 65 |
| Flash / torch | missing | 65 |
| NFC | out of scope (not pursued) | 65, 88 |
| Secure element | missing (not feasible) | 65 |
| Fingerprint | missing (not feasible) | 65 |
| UWB | missing (not feasible) | 65 |
| Suspend / resume | missing: resume fixes written, not tested on the phone | 57, 81, 88 |
