# 360Health

**Hard drive S.M.A.R.T. and hardware health monitor for modded Xbox 360 (RGH / JTAG / DevGL).**

[![Platform](https://img.shields.io/badge/platform-Xbox%20360-107C10)](#)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Status](https://img.shields.io/badge/status-research-orange)](docs/research.md)

[Русская версия](README.ru.md)

360Health is a homebrew `.xex` for the Xbox 360, in the spirit of *PS3 Health*. It shows the
health of the internal hard drive and the console itself:

| Area | Data | Source | Status |
|---|---|---|---|
| Thermals | CPU / GPU / EDRAM / motherboard temperature | SMC (`HalSendSMCMessage`, cmd `0x07`) | known |
| Console | SMC version, tilt, tray state, AV pack, power-on reason | SMC | known |
| System | Kernel version, hardware flags | `XboxKrnlVersion`, `XboxHardwareInfo` | known |
| HDD | Model, serial, firmware, capacity | ATA `IDENTIFY DEVICE` | **researching** |
| HDD | S.M.A.R.T. attributes, thresholds, overall status | ATA `SMART` (`0xB0`) | **researching** |
| DVD | Drive model / firmware | SCSI `INQUIRY` | planned |

> ⚠️ **Project status: research.** No public homebrew reads S.M.A.R.T. on the Xbox 360 yet,
> so the first milestone is [`probe`](probe/) — a log-only test executable that finds out
> how ATA commands can reach the drive. See [docs/research.md](docs/research.md).

## Safety

360Health only ever sends **read-only** commands to the hard drive. The ATA layer has a
hard-coded whitelist (`IDENTIFY DEVICE`, `SMART READ DATA`, `SMART READ THRESHOLDS`,
`SMART RETURN STATUS`); anything else is rejected before it reaches the kernel. The drive's
security sector is never touched.

## Requirements

- Xbox 360 able to run unsigned code: RGH, JTAG or DevGL.
- Dashboard 2.0.17559 (the final Metro dashboard). Older dashboards are untested — see below.
- To build: Visual Studio 2010 + Xbox 360 SDK (XDK). See [docs/BUILDING.md](docs/BUILDING.md).
  The XDK is proprietary and is **not** part of this repository.

## Compatibility

| Hack | Dashboard | HDD | Status |
|---|---|---|---|
| RGH | 17559 (Metro) | Stock 500 GB | 🧪 testing first |
| DevGL (Zero Fuses) | 17559 (Metro) | — | ⏳ after RGH |
| JTAG | any | any | ❔ untested |
| any | NXE / Blades (pre-Metro) | any | ❔ untested — kernel internals may differ |
| any | any | Third-party / USB storage | ❔ untested |

Tested on something not listed? Please open a [probe report](../../issues/new?template=probe-report.md).

## Usage (probe)

1. Copy `probe.xex` (renamed to `default.xex` if you like) to a folder on the console, e.g. over FTP from Aurora.
2. Launch it. It writes `probe.log` next to itself and returns to the dashboard.
3. Grab `probe.log` over FTP and attach it to an issue.

## Roadmap

- [x] Repository, build docs, research notes
- [ ] `probe`: SMC dump, kernel info, device enumeration, ATA pass-through tests
- [ ] Confirm a working ATA path on retail + DevGL kernels
- [ ] Main app: HDD / Thermals / System tabs, report export
- [ ] DVD drive info
- [ ] Release builds

## Credits

- [Free60 SMC documentation](https://free60.org/Hardware/Console/SMC/)
- [landaire/LaunchCode](https://github.com/landaire/LaunchCode) — SMC usage reference
- [jogolden/testdev](https://github.com/jogolden/testdev) — kernel export prototypes

## License

[MIT](LICENSE)
