# 360Health — notes for Claude

Homebrew `.xex` for the Xbox 360 (RGH / JTAG / DevGL) that shows hard drive S.M.A.R.T. and console health,
in the spirit of PS3 Health. Public repo, MIT. UI and code comments in English; the owner talks in Russian.

Read first: [README.md](README.md) (features, controls, building), [CHANGELOG.md](CHANGELOG.md), and the local notes in
`notes/` (git-ignored, never committed): `notes/research.md` (every confirmed fact about the kernel, SMC, ATA, the
DVD drive and the boot flash, with console test runs), `notes/logging-design.md`, `notes/building.md` (full setup and the test-suite details:
golden files, fixtures, layout dumps). Public files must not link to `notes/`.

## Build (WSL Debian, xsdk)

No Microsoft XDK. The toolchain is [xsdk](https://github.com/xenosworks/xsdk): `~/xsdk` (SDK, built with `make`)
and `~/xsdk-gcc` (GCC 15 for `powerpc-xsdk-elf`), both in the WSL Debian user's home. From Windows, call WSL
with a script file; Git Bash mangles absolute paths, so set `MSYS_NO_PATHCONV=1`:

```
cd src
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$HOME/xsdk/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build          # -> src/build/360Health.xex
```

Host tests (plain gcc, no xsdk): `cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir
tests/build --output-on-failure`, run in WSL (`notes/building.md`, "Testing"). Logic that needs no kernel goes in
`ata_parse.c` / `smc_parse.c` / `dvd_parse.c` / `flash_parse.c` (or `report.c`, `ui.c`), where the tests reach it;
`disk.c`, `smc.c`, `dvd.c` and `flash.c` keep the I/O.

Code builds with `-Wall -Wextra -Werror`. `xenia_scan` warnings at link time concern the Xenia emulator only.
xsdk's own docs are the reference for its API: `~/xsdk/docs/GUIDE.md`, `PITFALLS.md`, `HARDWARE.md`, and
`~/xsdk/samples/`. Its tests (e.g. `tests/probe_hdd_security.c`) show kernel calls proven on a real console.

## Kernel access

- Exports xsdk does not import are resolved at run time by ordinal (`src/kx.c`, `XexGetProcedureAddress`).
  Ordinals come from Xenia's `xboxkrnl_table.inc`; check there before adding one.
- The drive: `NtCreateFile("\Device\Harddisk0\Partition0")` + `NtDeviceIoControlFile(IOCTL_IDE_PASS_THROUGH
  0x4D028)` with the original Xbox layout. Data buffers from `MmAllocatePhysicalMemoryEx`. Commands with no data
  phase (SMART RETURN STATUS) must carry no buffer.
- The DVD drive (`src/dvd.c`): `\Device\CdRom0` with the same `IOCTL_IDE_PASS_THROUGH`, falling back to the device
  object (`IoSynchronousDeviceIoControlRequest`). Not SCSI pass-through: the 17559 kernel refuses INQUIRY from a
  title. It runs on a worker thread; a drive silent for 12 s is reported and left alone, its buffer never freed.
- The boot flash (`src/flash.c`): `NtCreateFile("\Device\Flash")` GENERIC_READ + `NtReadFile` at an offset. Header
  fields are big-endian. DashLaunch's version comes from the resident `launch.xex` (ordinal 1, `ldat`, ID `DL30`),
  not from the flash; the hack type is not exported, so 360Health works it out from the CB build itself.
- **Read-only, always.** ATA commands go through the whitelist in `src/ata_parse.c` (`IDENTIFY`, SMART `D0/D1/DA`,
  and `D5` READ LOG for log `00h` and `04h` only); SMC commands through the read list in `src/smc_parse.c` (never
  `0x8x/0x9x`); the DVD drive gets ATA `IDENTIFY PACKET DEVICE` (`A1`) only, through `src/dvd_parse.c` (never
  `A0` PACKET, vendor, unlock or key commands); the boot flash (`\Device\Flash`) is opened GENERIC_READ and read
  only at the 0x80-byte header and the 16-byte CB_A/CB_B headers, through `src/flash_parse.c` (never the keyvault,
  the SMC image or any key; no HV calls). `tests/test_whitelist.c` spells out all four lists on its own, so widening
  any fails the tests. Never write to the drive, never touch the security sector except to read it.
- ATA data is little-endian words on a big-endian CPU: parse byte by byte.

## Testing on the console

Console details (address, test consoles) are in `CLAUDE.local.md`, which is git-ignored. Test console A is an
RGH on kernel 2.0.17559 with FTP from Aurora. Credentials live in `%USERPROFILE%\_netrc`, which the owner keeps;
use `curl.exe --netrc`, and never ask for, read, print or type the password.

```
curl.exe -s --netrc --ftp-create-dirs -T src\build\360Health.xex "ftp://<console-ip>/Hdd1/Apps/360Health/360Health.xex"
curl.exe -s --netrc "ftp://<console-ip>/Hdd1/Apps/360Health/360Health.log" -o logs\360Health-rgh-N.log
```

The owner launches the `.xex` from Aurora (Hdd1 > Apps > 360Health) and exits with **B**; FTP is down while a
title runs. A release build keeps no log unless `debug.txt` sits beside the `.xex` (no dumps then); the debug build
(`-DHEALTH_DEBUG_LOG=ON`, e.g. `src/build-debug`, deployed as `360Health-debug.xex`) always logs, dumps included,
to `360Health-debug.log`. Log through `src/hlog.h`, never `xsdk_log_write` directly (`notes/logging-design.md`). The
log is written line by line: a log without `exit: status` ended in a hang or crash; without a log, a
`360Health.step` left beside the `.xex` names the step a run stopped at. `logs/` is git-ignored because old logs
hold the drive serial; never commit a serial. Console B is DevGL (Zero Fuses). Record every run in
`notes/research.md`.

## Versions and releases

- The version lives in `#define APP_VERSION` (`src/main.c`) and `VERSION` in `src/CMakeLists.txt`; keep them
  equal. Every change gets a line under `## [Unreleased]` in CHANGELOG.md (Keep a Changelog).
- To release: move Unreleased into `## [X.Y.Z] - date`, bump the version, commit, push, then
  `git tag -a vX.Y.Z -m "360Health X.Y.Z" && git push origin vX.Y.Z`. CI (`.github/workflows/build.yml`) checks the
  tag matches the code, builds both builds, and publishes a full release with the `.xex`, `360Health-debug.xex`, a
  zip, `silverdash-app.json` and the CHANGELOG section.
- The Silverdash360 store lists the latest full release (it skips pre-releases) from its `silverdash-app.json`: CI
  adds `version` and `package` to `.github/silverdash-app.json`. Keep `launch` equal to the `.xex` name in the zip.
- CI pins xsdk to a commit (`XSDK_REF`); the toolchain is cached, so a build takes about a minute. The cache key
  hashes `xsdk/tools/toolchain/**`: bumping `XSDK_REF` rebuilds the toolchain (~25 min) only if that folder changed.
- Commit or push only when the owner asks.
