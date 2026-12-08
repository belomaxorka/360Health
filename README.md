# 360Health

**Hard drive S.M.A.R.T. and hardware health monitor for modded Xbox 360 (RGH / JTAG / DevGL).**

[![Platform](https://img.shields.io/badge/platform-Xbox%20360-107C10)](#)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Build](https://github.com/belomaxorka/360Health/actions/workflows/build.yml/badge.svg)](https://github.com/belomaxorka/360Health/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/belomaxorka/360Health?include_prereleases)](https://github.com/belomaxorka/360Health/releases)
[![Status](https://img.shields.io/badge/status-research-orange)](docs/research.md)

[Русская версия](README.ru.md)

360Health is a homebrew `.xex` for the Xbox 360, in the spirit of *PS3 Health*. It shows the
health of the internal hard drive and the console itself:

| Area | Data | Source | Status |
|---|---|---|---|
| Thermals | CPU / GPU / EDRAM / motherboard temperature | SMC (`HalSendSMCMessage`, cmd `0x07`) | known |
| Console | SMC version, tilt, tray state, AV pack, power-on reason | SMC | known |
| System | Kernel version, hardware flags | `XboxKrnlVersion`, `XboxHardwareInfo` | known |
| HDD | Model, serial, firmware, capacity | ATA `IDENTIFY DEVICE` | ✅ works (RGH) |
| HDD | S.M.A.R.T. attributes, thresholds, overall status | ATA `SMART` (`0xB0`) | ✅ works (RGH) |
| HDD / SSD | Drive type (SSD, TRIM, rpm), SSD life used, data written | `IDENTIFY` words 169 / 217, ATA Device Statistics log (`SMART READ LOG`, log `04h`) | ✅ works (DevGL, Samsung SSD) |
| DVD | Drive model / firmware | SCSI `INQUIRY` | planned |

> ⚠️ **Project status: early.** 360Health reads S.M.A.R.T. on a retail-kernel RGH console through the kernel's
> `IOCTL_IDE_PASS_THROUGH` and shows it with live temperatures; other consoles are untested.
> See [docs/research.md](docs/research.md).

## Safety

360Health only ever sends **read-only** commands to the hard drive. The ATA layer has a
hard-coded whitelist (`IDENTIFY DEVICE`, `SMART READ DATA`, `SMART READ THRESHOLDS`,
`SMART RETURN STATUS`, and `SMART READ LOG` for the log directory and the Device Statistics log only); anything else is rejected before it reaches the kernel. The drive's
security sector is never touched.

## Requirements

- Xbox 360 able to run unsigned code: RGH, JTAG or DevGL.
- Dashboard 2.0.17559 (the final Metro dashboard). Older dashboards are untested — see below.
- To build: Windows with WSL (Debian) or Linux, and the open-source [xsdk](https://github.com/xenosworks/xsdk)
  toolchain. No Microsoft XDK needed. See [docs/BUILDING.md](docs/BUILDING.md).

## Compatibility

| Hack | Dashboard | HDD | Status |
|---|---|---|---|
| RGH | 17559 (Metro) | Stock 500 GB (Seagate ST500LM012) | ✅ works (probe 0.2.0+) |
| DevGL (Zero Fuses) | 17559 (Metro) | Samsung 870 EVO 1 TB (SSD) | ✅ works (0.4.0) |
| JTAG | any | any | ❔ untested |
| any | NXE / Blades (pre-Metro) | any | ❔ untested — kernel internals may differ |
| any | any | Third-party / USB storage | ❔ untested |

Tested on something not listed? Please open a [probe report](../../issues/new?template=probe-report.md).

## Usage

1. Copy `360Health.xex` to a folder on the console, e.g. over FTP from Aurora.
2. Launch it. Three tabs, each with a colour grade (green good, amber caution, red bad):
   - **HDD**: model, type (SSD with TRIM, or HDD with its rpm), serial, firmware, capacity, the drive's own SMART
     verdict, power-on time, sector counters and the full SMART table, graded the way CrystalDiskInfo grades it;
     for an SSD also **life used** and **data written**, from the drive's ATA Device Statistics log, or marked
     approximate when they come from a vendor attribute (B1, CA, E7, E9; F1 on Samsung). An SSD's life used joins
     the grade: caution from 90%, bad from 100%;
   - **Thermals**: CPU, GPU, EDRAM and board temperatures, refreshed every second, with the session's min / max and
     the last minute as a graph;
   - **System**: kernel, SMC version, power-on reason, tray, AV cable, orientation.

   On an SD output (composite, 640x480) the screen keeps to the TV's safe area and the SMART table gets its own
   **SMART** tab. On a 4:3 screen (e.g. 1024x768 over HDMI) the picture is letterboxed.

   | Button | Action |
   |---|---|
   | **LB / RB** or D-pad ←/→ | Switch tab |
   | D-pad ↑/↓ | Scroll the SMART table |
   | **X** | Save a text report, `360Health-YYYYMMDD-HHMMSS.txt`, beside the `.xex` |
   | **B** or **Back** | Exit |
3. To report a problem, attach the report (the drive serial is masked). If the previous run hung or crashed, the next
   launch says so and the report's **[Diagnostics]** section names the step it stopped at.
4. 360Health keeps no log by default. For a log, put an empty `debug.txt` beside the `.xex`: the next run writes
   `360Health.log` (steps and readings, no raw dumps). Developers can use `360Health-debug.xex` from the release,
   which always logs and adds hex dumps. Logs mask the serial and the drive's World Wide Name.

## Roadmap

- [x] Repository, build docs, research notes
- [x] `probe`: SMC dump, kernel info, device enumeration, ATA pass-through tests
- [x] Working ATA path on a retail kernel (RGH, 17559): IDENTIFY + SMART data/thresholds
- [x] Same on DevGL
- [x] CI builds and tagged releases ([CHANGELOG](CHANGELOG.md))
- [x] Main app: HDD / Thermals / System tabs, health grades, live temperatures, report export (0.4.0)
- [x] SSD health: drive type, life used, data written from the Device Statistics log (next release)
- [ ] DVD drive info
- [ ] Release builds

## Credits

- [Free60 SMC documentation](https://free60.org/Hardware/Console/SMC/)
- [landaire/LaunchCode](https://github.com/landaire/LaunchCode) — SMC usage reference
- [jogolden/testdev](https://github.com/jogolden/testdev) — kernel export prototypes
- [xenosworks/xsdk](https://github.com/xenosworks/xsdk) — the open-source SDK and toolchain 360Health builds with
- [Xenia](https://github.com/xenia-project/xenia) — kernel export ordinals

## License

[MIT](LICENSE)
