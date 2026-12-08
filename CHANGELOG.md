# Changelog

All notable changes to 360Health. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/) (0.x: research, anything may change).

## [Unreleased]

### Changed
- CI uses the Node.js 24 releases of its actions (`checkout@v7`, `cache@v6`, `upload-artifact@v7`,
  `download-artifact@v8`); Node.js 20 is deprecated on GitHub Actions.

## [0.4.1] - 2026-12-08

Tested on DevGL (console B, Samsung 870 EVO SSD, composite cable).

### Added
- Compact layout for outputs below 1280x720, such as the 640x480 of a composite cable: everything inside the TV's
  title-safe area, the SMART table on its own **SMART** tab.
- Names for SSD SMART attributes (B1, B3, B5, B6, B7, EB, F1).
- AV pack `0x03` named Composite (seen with an RCA cable on SMC 1.51).

### Fixed
- On a 640x480 output the screen ran off the right and bottom edges, and the version overlapped "Console health".
- Drives that keep no lifetime temperature range (Samsung SSDs) showed "lifetime 0-0".

## [0.4.0] - 2026-12-08

The probe becomes the app: `360Health.xex`.

### Added
- Tabs: **HDD**, **Thermals** and **System**, switched with LB / RB or the D-pad.
- Colour health grades (good / caution / bad) for the drive, each temperature, each tab and the console overall.
- HDD tab: identity, the drive's own SMART verdict, power-on time, power cycles, sector counters and the full SMART
  table, scrollable with the D-pad.
- Live temperatures: the SMC is read once a second; each sensor shows a bar, the session's min / max and the last
  60 seconds as a graph. The tray state and orientation are read again every second too.
- **X** saves a text report, `360Health-YYYYMMDD-HHMMSS.txt`, beside the `.xex`; the drive serial is masked to its last
  four characters.

### Changed
- The title is `360Health.xex` (was `probe.xex`), its log `360Health.log`; release assets follow.
- The `\Device` object listing runs only when a `devices.txt` sits beside the `.xex`: its prototypes are unconfirmed.
- The security-sector check no longer writes the serial to the log.
- SMART temperature attributes (BE, C2) show their raw value as current °C and lifetime range, not a packed number.
- The log records how many SMC queries ran and how long they took.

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

[Unreleased]: https://github.com/belomaxorka/360Health/compare/v0.4.1...HEAD
[0.4.1]: https://github.com/belomaxorka/360Health/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/belomaxorka/360Health/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/belomaxorka/360Health/compare/v0.1.0...v0.3.0
[0.1.0]: https://github.com/belomaxorka/360Health/releases/tag/v0.1.0
