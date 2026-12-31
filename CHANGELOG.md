# Changelog

All notable changes to 360Health. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/) (0.x: research, anything may change).

## [Unreleased]

### Added
- Releases carry `silverdash-app.json`, the manifest the
  [Silverdash360 store](https://digiex.github.io/Silverdash360-Store/) lists 360Health from.

### Changed
- CI publishes full releases instead of pre-releases, which the store skips.

## [0.6.0] - 2026-12-09

Motherboard revision, DVD drive model and firmware, and the boot image (JTAG/RGH1/RGH2/RGH3) with the DashLaunch
version, all read-only; diagnostic logging split from user output, a hang trail and host tests; the repository tidied
for a public release.

### Added
- Motherboard on the System tab and in the report (Xenon, Zephyr, Falcon, Jasper, Trinity, Corona, Winchester),
  decoded from the board type the kernel keeps in `XboxHardwareInfo->Flags` bits 31..28; nothing new is read.
- Boot image on the System tab and in the report: JTAG, Glitch (RGH1), Glitch2 (RGH1.2/2) or Glitch2m (devkit
  CB), named from the CB bootloader's build as DashLaunch's installer names it, with the CB (and CB_B) build; and
  RGH3, which DashLaunch's table doesn't know, by its CB_B (build 15432, RGH3's own loader; seen on console A). Read
  from `\Device\Flash`, opened for reading only: the 0x80-byte flash header and the 16-byte CB_A and CB_B headers,
  nothing else; every read passes its own list (`src/flash_parse.c`), which keeps out the keyvault and the SMC image
  whatever the header says, spelled out again in the host tests. No hypervisor call, no key, no serial.
- DashLaunch version on the System tab and in the report, from the block its resident `launch.xex` exports
  (ordinal 1), if it is loaded.
- Boot flash type beside the motherboard: eMMC (Corona 4 GB) or NAND, from `XboxHardwareInfo->Flags` bit 17.
- The compact (640x480) System tab drops CPU threads and PCI bridge revision to make room; the report keeps them.
- DVD drive on the System tab and in the report (**[DVD drive]**): model and firmware revision, from one read-only
  command, ATA `IDENTIFY PACKET DEVICE`, sent through `IOCTL_IDE_PASS_THROUGH` on `\Device\CdRom0`; the drive's
  serial is never kept. The command has its own read-only list (`src/dvd_parse.c`), spelled out again in the host
  tests. It runs on a worker thread: a drive that doesn't answer in 12 s is reported as such and the app goes on.
  Custom drive firmware (iXtreme, LT+) is not detected: it reports itself as stock, and nothing read-only tells them
  apart.
- Hang trail: before each kernel, ATA and SMC step 360Health writes the step's name to `360Health.step` beside the
  .xex and deletes it on a normal exit. If the next launch finds it, an amber notice says the previous run did not
  finish, and the report's new **[Diagnostics]** section names the step. It holds step names only.
- `debug.txt` beside the .xex keeps `360Health.log` on a release build: errors, steps and readings, no hex dumps.
- Debug build (`-DHEALTH_DEBUG_LOG=ON`), published by CI as `360Health-debug.xex`: always logs, hex dumps included.
- The log names each step *before* its call (`step: …`), so a hang's last line is the call that hung, and gives the
  ATA status and error registers after each pass-through command, and the xsdk commit.
- Host tests (`tests/`, ctest, plain gcc, no xsdk or console; README, "Building"): IDENTIFY, SMART and
  Device Statistics parsing against both test consoles' dumps and synthetic edge cases; grades at their boundaries;
  every ATA command x feature x log address and every SMC command against the read-only lists; both screen layouts,
  every tab, against the frame, the title-safe area, overlaps and the glyph budget; the report against golden files;
  fixtures checked for drive serials. CI runs them in a `tests` job that the release job needs.
- Screenshot build (`-DHEALTH_SCREENSHOT=ON`, never released): **Y** saves the frame as a BMP beside the .xex, read
  back from the front buffer, and the HDD tab shows the serial masked as reports do.
- Screenshots of every tab (1280x720) and of the compact layout (640x480) in both READMEs, taken on the consoles with
  that build.

### Changed
- The parsing and grading left `disk.c` and `smc.c` for `ata_parse.c` and `smc_parse.c`, which need no kernel; the
  I/O, the order of commands and the log lines are unchanged. The ATA and SMC read-only lists live there too.
- **The release build writes no log by default.** xsdk opens `360Health.log` before `main`; without `debug.txt`
  360Health closes and deletes it at once. The report on X is the only file left.
- All logging goes through `src/hlog.h` (levels error / trace / info / dump, compile-time ceiling) in place of
  direct `xsdk_log_write` calls. Release builds compile the dumps out and no longer send SMC commands 04 and 16,
  which were only dumped.
- The status line shows in place of the button hints when the two would overlap (long messages, 4:3 frames).
- The source folder `probe/`, named in the research phase, is now `src/`, and `PROBE_VERSION` is `APP_VERSION`; CI's
  build paths and tag check follow.
- README and README.ru rewritten as a product page: features by area, controls, install, requirements, a short
  compatibility statement, safety and a short Building section. The roadmap and the "research" status are gone.
- The issue template is now a general bug / compatibility report (`bug-report.md`).

### Removed
- The `docs/` folder: the build guide is folded into the README; the research notes and the logging design are kept
  out of the repository from now on (they remain in the git history).

### Fixed
- Full layout, found by the layout test: on the HDD tab a long model (ATA allows 40 characters) or value ran into the
  SMART table; the drive's fields now end two cells before it. A status message is cut at the frame's right edge
  instead of running past it.

### Security
- Hex dumps of IDENTIFY blank the serial (words 10-19) and the World Wide Name (words 108-111), which the log used to
  hold in full. `-DHLOG_UNREDACTED` keeps them, for research only.
- README and the issue template ask for the report, and for a log only when made with `debug.txt` or the debug build.

## [0.5.0] - 2026-12-09

SSD health, tested on console A (HDD, no Device Statistics log) and console B (Samsung 870 EVO SSD).

### Added
- SSD health. The HDD tab (both layouts) and the report show the drive type from IDENTIFY (`SSD (TRIM)` from word 217
  = 1 and word 169 bit 0, or `HDD, 5400 rpm`), the **life used** (%) and the **data written** (GB / TB), each with
  its source.
- ATA Device Statistics log (ACS-3, log `04h`): `SMART READ LOG` (`B0/D5`) joins the read-only whitelist, only for
  the log directory (`00h`) and log `04h`. 360Health reads the directory, then page 0 if the log exists, then the
  pages it lists among 1 (power-on hours, logical sectors written / read), 5 (temperature, lifetime highest / lowest)
  and 7 (Percentage Used Endurance Indicator). Only values whose supported and valid bits are set are used; every
  page read is logged in hex.
- Fallbacks, marked approximate: life used from the normalized value of B1 (Samsung), CA (Crucial / Micron), E7 or
  E9; data written from F1 × 512 B on Samsung drives, or F1's raw number for other models.
- An SSD's life used joins the HDD grade: caution from 90%, bad from 100%; the reason names it.
- The drive temperature (and its lifetime range) comes from the Device Statistics log when SMART has none.
- The report lists the Device Statistics pages and their values.

### Changed
- HDD tab: the full layout's rows are 23 px apart (were 26) to fit the new fields; the compact layout puts serial and
  firmware, SMART and the self-check, and power-on time and cycles on one row each to stay within 51 x 19 cells.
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

[Unreleased]: https://github.com/belomaxorka/360Health/compare/v0.6.0...HEAD
[0.6.0]: https://github.com/belomaxorka/360Health/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/belomaxorka/360Health/compare/v0.4.1...v0.5.0
[0.4.1]: https://github.com/belomaxorka/360Health/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/belomaxorka/360Health/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/belomaxorka/360Health/compare/v0.1.0...v0.3.0
[0.1.0]: https://github.com/belomaxorka/360Health/releases/tag/v0.1.0
