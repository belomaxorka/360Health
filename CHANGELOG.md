# Changelog

All notable changes to 360Health. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/) (0.x: research, anything may change).

## [Unreleased]

## [0.3.0] - 2026-12-08

### Added
- Drive health verdict (Good / Caution / Bad) from the SMART values and thresholds, the way CrystalDiskInfo
  judges it.
- Temperature attributes (0xBE, 0xC2) shown as current / min / max °C.
- Names for more SMART attributes (02, 08, 0B, C3, C8, DF, E1).
- Fallback path to the disk through its device object (`IoSynchronousDeviceIoControlRequest`) and a read-only
  look at the security sector, used when the file handle path fails.
- GitHub Actions: builds `probe.xex` with xsdk on every push, publishes a release for every `v*` tag.

### Fixed
- Exit button: all four controllers are polled, and **Back** or **B** leaves (0.2.0 read controller 1 only).
- `SMART RETURN STATUS` is sent without a data buffer (0.2.0 got `0xC000016B` with one).

## [0.2.0] - 2026-12-08

First build that ran on a console (RGH, kernel 2.0.17559): it confirmed that `IOCTL_IDE_PASS_THROUGH` reaches
the drive. Tested only, never published as a binary; superseded by 0.3.0.

### Changed
- Toolchain: the open-source [xsdk](https://github.com/xenosworks/xsdk) (GCC 15) instead of the Microsoft XDK.
  Builds in WSL/Linux; no proprietary SDK needed.
- Probe rewritten in C. Kernel exports xsdk does not import are resolved at run time by ordinal.

### Added
- SMC readout: CPU / GPU / EDRAM / board temperatures, SMC version, power-on reason, tray, AV pack, orientation.
- Disk: geometry, ATA `IDENTIFY DEVICE`, `SMART READ DATA`, `SMART READ THRESHOLDS`, with a read-only whitelist.
- Kernel object listing of `\Device` and `\Device\Harddisk0`.
- On-screen summary, full details in `probe.log` beside the `.xex`.

## [0.1.0] - 2026-12-08

### Added
- Repository: README (EN/RU), MIT license, research notes, issue template.
- First probe draft for the Microsoft XDK (never built; replaced in 0.2.0).

[Unreleased]: https://github.com/belomaxorka/360Health/compare/v0.3.0...HEAD
[0.3.0]: https://github.com/belomaxorka/360Health/compare/v0.1.0...v0.3.0
[0.1.0]: https://github.com/belomaxorka/360Health/releases/tag/v0.1.0
