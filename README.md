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
| DVD | Drive model / firmware | SCSI `INQUIRY` | planned |

> ⚠️ **Project status: research.** The [`probe`](probe/) already reads S.M.A.R.T. on a retail-kernel RGH
> console through the kernel's `IOCTL_IDE_PASS_THROUGH`; the full app is next. See [docs/research.md](docs/research.md).

## Safety

360Health only ever sends **read-only** commands to the hard drive. The ATA layer has a
hard-coded whitelist (`IDENTIFY DEVICE`, `SMART READ DATA`, `SMART READ THRESHOLDS`,
`SMART RETURN STATUS`); anything else is rejected before it reaches the kernel. The drive's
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
| DevGL (Zero Fuses) | 17559 (Metro) | — | ⏳ after RGH |
| JTAG | any | any | ❔ untested |
| any | NXE / Blades (pre-Metro) | any | ❔ untested — kernel internals may differ |
| any | any | Third-party / USB storage | ❔ untested |

Tested on something not listed? Please open a [probe report](../../issues/new?template=probe-report.md).

## Usage (probe)

1. Copy `probe.xex` to a folder on the console, e.g. over FTP from Aurora.
2. Launch it. It writes `probe.log` next to itself and shows a summary; **Back** exits.
3. Grab `probe.log` over FTP and attach it to an issue.

## Roadmap

- [x] Repository, build docs, research notes
- [x] `probe`: SMC dump, kernel info, device enumeration, ATA pass-through tests
- [x] Working ATA path on a retail kernel (RGH, 17559): IDENTIFY + SMART data/thresholds
- [ ] Same on DevGL
- [x] CI builds and tagged releases ([CHANGELOG](CHANGELOG.md))
- [ ] Main app: HDD / Thermals / System tabs, report export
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
