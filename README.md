# Mainline Linux on the Samsung Galaxy S21 Ultra

Bring-up of a mainline-based Linux kernel and an Arch Linux userspace on the SM-G998B (codename `p3s`,
Exynos 2100).

**Everything here is experimental.** Kernels, modules, patches and scripts can hang the phone, corrupt its
storage or damage its hardware. Charging, power, thermal and memory-clock code is included. Nothing is
supported or guaranteed. Read a script before you run it, keep a way to restore stock firmware, and use it
at your own risk.

## Status

Hardware status is in [HARDWARE.md](HARDWARE.md), with the full matrix in
[orchestration/artifacts/65-hardware-matrix.md](orchestration/artifacts/65-hardware-matrix.md). It is
compiled from working notes, not from a fresh check of the phone.

## Layout

| Path | Contents |
|---|---|
| `dp/` | DisplayPort Alt Mode and panel modules (`p3s_*`), reference sources (`ref/`), saved kernel logs (`results/`) |
| `drivers-oot/` | Out-of-tree drivers |
| `diag/` | Diagnostic modules |
| `patches/` | Kernel patches, grouped by function |
| `staging/` | Services, scripts and configuration for the phone's userspace |
| `packaging/` | Initramfs and boot image recipe |
| `tests/` | Test kits |
| `plans/` | Work plans |
| `research/` | Notes on sources and the device |
| `orchestration/` | Numbered reports from each work step (`artifacts/`) |

## Kernel sources

The kernel trees are not part of this repository. The kernel branches live in a fork of
[omnipha/linux-samsung-s21-exynos2100](https://github.com/omnipha/linux-samsung-s21-exynos2100), published
separately. They form a stack, each built on the one before: `extdisp` (on the omnipha base), `idle-states`,
`merged-1`, `pd-request`, `typec-replug`, `idle-pmu`, `typec-water` (also called merged5), then `merged6` and
`merged7-modem`, then `merged7`. `merged8` starts from a later base. Paths like `src/wt-merged8` in the notes
are local worktrees. The artifact reports record which commit each build used.

## About the notes

The notes are working documents, partly written by AI agents. They refer to files that are not published
here (firmware, images, build output, some third-party material). Private values are replaced by
placeholders such as `<serial>`, `<user>`, `<build-host>`, `aa:bb:cc:dd:ee:ff` and documentation address
ranges (`192.0.2.x`, `198.51.100.x` for the USB network gadget, `203.0.113.x`). Substitute your own values
before running any command.

The patches in `patches/unboundsrv/` are not copied here; `patches/unboundsrv/SOURCE` records where they
come from.

## Licence

See [LICENSE](LICENSE). Kernel modules and patches are GPL-2.0-only; documentation and notes are CC-BY-4.0.
