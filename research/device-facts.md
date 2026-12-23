# The owner's SM-G998B, read over adb on 2026-12-23 (stock, locked, nothing changed)

| Item | Value | Meaning |
|---|---|---|
| adb serial | <serial> | use `adb -s` with this on every command; an S24 Ultra is often attached too |
| Model / codename | SM-G998B / p3s | correct model |
| Firmware (AP and bootloader) | G998BXXSJHZC2 | binary J, the newest build; Android 15, One UI 7.0, patch 2026-01-01 |
| Modem | G998BXXSJHZA6 | |
| Region (CSC) | XSA, Australia | stock restore package must be XSA / HZC2 or newer binary J |
| Hardware revision | 22 (`ro.boot.revision`), `ro.boot.dtbo_idx` 7 | matches stock tree `p3s_eur_openx_w01_r22.dts` |
| RAM | MemTotal 10829476 kB | the 12 GB variant, same as the omnipha test unit |
| Storage | 225 G data partition, 15 G used | |
| Bootloader lock | locked (`ro.boot.flash.locked` 1, verified boot green) | |
| OEM unlocking | toggle present, currently off (`sys.oem_unlock_allowed` 0) | owner reports it can be switched on |
| Knox warranty bit | 0 | not tripped yet |
| KnoxGuard | `knox.kg.state` Completed, `ro.boot.kg` 0x4 | not locked or pre-normal |
| Boot device | 13100000.ufs | |

Open point: bootloader unlock is documented by other projects only on binary I (HYK1). This unit is on binary J
(HZC2). The toggle being available is a good sign but the unlock itself is untested on J.
