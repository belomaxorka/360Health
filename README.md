# 360Health

**Hard drive and console health monitor for modded Xbox 360 consoles (RGH / JTAG / DevGL).**

[![Platform](https://img.shields.io/badge/platform-Xbox%20360-107C10)](#)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Build](https://github.com/belomaxorka/360Health/actions/workflows/build.yml/badge.svg)](https://github.com/belomaxorka/360Health/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/belomaxorka/360Health?include_prereleases)](https://github.com/belomaxorka/360Health/releases)

[Русская версия](README.ru.md)

360Health is a homebrew app for the Xbox 360. It reads the internal drive's
S.M.A.R.T. data and the console's own sensors, grades them green / amber / red, and shows everything on one screen
with live temperatures. It never writes anything to the drive.

![HDD tab](.github/screenshots/hdd.png)

| Thermals | System |
|---|---|
| ![Thermals tab](.github/screenshots/thermals.png) | ![System tab](.github/screenshots/system.png) |

## Features

- **Drive health.** Model, firmware, capacity, power-on time and the full S.M.A.R.T. table with thresholds, graded
  the way CrystalDiskInfo grades it, next to the drive's own SMART verdict. Reallocated, pending and uncorrectable
  sectors are called out.
- **HDD or SSD.** The drive type is detected (SSD with TRIM, or HDD with its rpm). For an SSD, **life used** and
  **data written** come from the drive's ATA Device Statistics log, falling back to vendor attributes (marked
  approximate). Life used counts towards the grade.
- **Thermals.** CPU, GPU, EDRAM and board temperatures, refreshed every second, with the session's min / max, a
  one-minute graph and a grade for each sensor.
- **System.** Motherboard (Xenon to Winchester) and its boot flash (NAND or eMMC), kernel and SMC versions, power-on
  reason, tray state, AV cable and console orientation.
- **Boot image.** How the console runs unsigned code, named from the bootloader (CB) build as DashLaunch names it:
  JTAG, Glitch (RGH1), Glitch2 (RGH1.2, RGH2) or Glitch2m (a devkit CB), plus RGH3, which DashLaunch doesn't know
  (its CB_B is RGH3's own loader), with the CB build itself; and the DashLaunch version, if it is loaded. RGH1.2 and
  RGH2 can't be told apart this way: they differ in the glitch chip and the SMC image, not in the CB.
- **DVD drive.** Model and firmware revision as the drive reports them (e.g. Lite-On DG-16D5S, 1175). Custom drive
  firmware (iXtreme, LT+) is not detected: it reports itself as stock, and nothing read-only tells them
  apart.
- **Report export.** One button saves a plain-text report beside the app, with the drive serial masked, ready to
  attach to a forum post or an issue.
- **SD and HD output.** HDMI and VGA at 720p / 1080p, 4:3 screens letterboxed, and a compact layout for composite
  640x480 that keeps to the TV's safe area.
- **Read-only by design.** See [Safety](#safety).

<img src=".github/screenshots/compact.png" alt="Compact layout on a composite output" width="480">

*Compact layout on a composite (640x480) output.*

## Requirements

- An Xbox 360 that runs unsigned code: RGH, JTAG or DevGL.
- Dashboard 2.0.17559 (the final one).
- A way to copy files to the console and launch a `.xex`, e.g. Aurora with its FTP server.

## Install and use

1. Download `360Health.xex` from [Releases](https://github.com/belomaxorka/360Health/releases).
2. Copy it to a folder on the console, e.g. `Hdd1:\Apps\360Health\`.
3. Launch it from Aurora (or any file browser that runs `.xex` files).

| Button | Action |
|---|---|
| **LB / RB** or D-pad ← / → | Switch tab |
| D-pad ↑ / ↓ | Scroll the SMART table |
| **X** | Save a text report, `360Health-YYYYMMDD-HHMMSS.txt`, beside the `.xex` |
| **B** or **Back** | Exit |

If a run hangs or crashes, the next launch says so, and the report's **[Diagnostics]** section names the step it
stopped at. For a log, put an empty `debug.txt` beside the `.xex`: the next run writes `360Health.log`. Logs and
reports mask the serial and the drive's World Wide Name.

## Compatibility

360Health has been tested and works on RGH and DevGL consoles on the final dashboard, with the stock hard drive and
with a SATA SSD, over HDMI / VGA-class progressive outputs and composite SD, on 4:3 and 16:9 screens.

Running it on another setup (JTAG, an older dashboard, another drive or output)? Please
[open a report](../../issues/new?template=bug-report.md), whether it works or not.

## Safety

360Health only ever sends **read-only** commands to the drive. The ATA layer has a hard-coded whitelist
(`IDENTIFY DEVICE`, `SMART READ DATA`, `SMART READ THRESHOLDS`, `SMART RETURN STATUS`, and `SMART READ LOG` for the
log directory and the Device Statistics log only); anything else is rejected before it reaches the kernel, and the
host tests check every possible command against that list. SMC access is limited to read commands the same way. The
drive's security sector is never touched. The DVD drive gets one command, ATA `IDENTIFY PACKET DEVICE`, and
nothing else: no SCSI, vendor, unlock or key commands, and its serial is never shown. The boot flash is opened for
reading only, and only three plain headers are read from it, each through its own list: the flash header and the two
16-byte bootloader headers. Never the keyvault, the SMC image or any key; no hypervisor call.

## Building

360Health builds with the open-source [xsdk](https://github.com/xenosworks/xsdk) toolchain on Linux or in WSL
(Debian). No Microsoft XDK is needed.

```bash
# Once: packages, xsdk and its GCC toolchain (~10-20 min)
sudo apt install -y build-essential bison flex texinfo libgmp-dev libmpfr-dev libmpc-dev \
  curl xz-utils patch python3 cmake ninja-build git
git clone https://github.com/xenosworks/xsdk.git ~/xsdk && cd ~/xsdk
PREFIX=$HOME/xsdk-gcc WORK=$HOME/xsdk-gcc-work JOBS=$(nproc) bash tools/toolchain/build.sh
make -j$(nproc)

# 360Health -> src/build/360Health.xex
cmake -S src -B src/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$HOME/xsdk/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build src/build
```

Options: `-DHEALTH_DEBUG_LOG=ON` always logs, with hex dumps (the release's `360Health-debug.xex`);
`-DHEALTH_SCREENSHOT=ON` makes **Y** save the screen as a BMP and shows the serial masked.

Host tests (plain gcc, no xsdk, no console) cover parsing, grading, the read-only whitelists, the screen layout at
every supported resolution and the text report:

```bash
cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir tests/build --output-on-failure
```

Changes are listed in the [CHANGELOG](CHANGELOG.md).

## Credits

- [xenosworks/xsdk](https://github.com/xenosworks/xsdk) — the open-source SDK and toolchain 360Health builds with
- [Free60 SMC documentation](https://free60.org/Hardware/Console/SMC/)
- [landaire/LaunchCode](https://github.com/landaire/LaunchCode) — SMC usage reference
- [jogolden/testdev](https://github.com/jogolden/testdev) — kernel export prototypes
- [Xenia](https://github.com/xenia-project/xenia) — kernel export ordinals

360Health was inspired by [PS3 Health](https://github.com/lucasdaddiego/ps3-health).

## License

[MIT](LICENSE)
