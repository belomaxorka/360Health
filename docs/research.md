# Research notes

Status legend: ✅ confirmed by public source code · 🧪 to verify on hardware · ❓ unknown

## 1. SMC (System Management Controller) — ✅

The SMC is an 8051 core in the southbridge. The kernel exposes it via:

```c
// xboxkrnl.exe export #41
VOID NTAPI HalSendSMCMessage(LPVOID request16, LPVOID reply16 /* NULL if no reply */);
```

Both buffers are 16 bytes; byte 0 is the command ID. Hardware FIFO (for reference only, we use the
kernel call): send `0xEA001080`, reply `0xEA001090`.

| Cmd | Meaning | Reply layout |
|---|---|---|
| `0x01` | Power-on reason | `[1]` = reason code |
| `0x04` | RTC | `[1..6]` clock |
| `0x07` | Temperatures | `[1..2]` CPU, `[3..4]` GPU, `[5..6]` EDRAM, `[7..8]` board; each little-endian 8.8 fixed point °C (`(lo | hi<<8) / 256.0`) |
| `0x0A` | Tray state | `([1] & 0x0F) % 5` → 0 open, 1 unknown, 2 closed, 3 opening, 4 closing |
| `0x0F` | AV pack | `[1]`: 0x1F HDMI, 0x13 HDMI+audio, 0x0F component, 0x5B VGA, 0x43 composite TV, 0x4F composite HD (0x54 seen in the wild, unknown) |
| `0x11` | Read ANA | needs 6-byte request — **not used** |
| `0x12` | SMC version | `[2].[3]` major.minor |
| `0x16` | IR address | `[1]` |
| `0x17` | Tilt | `[1]` bit 0: 0 horizontal, 1 vertical |

Commands `0x8x / 0x9x` are **writes** (power, LEDs, tray, fans, RTC) — the probe and app never send them.

Fan speed: there is no confirmed *read* command for fan RPM; `0x89`/`0x94` only set speed. ❓

Other kernel exports of interest: `HalGetPowerUpCause` (#620), `XboxKrnlVersion` (#344,
`{Major, Minor, Build, Qfe}`), `XboxHardwareInfo` (#342, `{Flags, NumberOfProcessors,
PCIBridgeRevisionID, ..., BldrMagic, BldrFlags}`).

Sources: free60.org/Hardware/Console/SMC, landaire/LaunchCode `smc.cpp`, jogolden/testdev
`xkelib/kernel/_kernelext.h`.

## 2. Hard drive ATA commands — ❓ (main research target)

Facts:
- The internal HDD is SATA, behind the southbridge SATA controller. Kernel device:
  `\Device\Harddisk0\Partition0` (whole disk) and `\Device\Harddisk0\Partition1` (data). 🧪
- The kernel itself issues ATA `IDENTIFY DEVICE` at boot and compares model/serial with the
  signed security sector (sector 16) — so an ATA command path exists inside the SATA driver.
- No public 360 homebrew reads S.M.A.R.T. (as of this writing).
- On the original Xbox, the disk driver accepted `IOCTL_IDE_PASS_THROUGH` = `0x0004D028`
  (`CTL_CODE(IOCTL_SCSI_BASE, 0x040A, METHOD_BUFFERED, FILE_READ_ACCESS|FILE_WRITE_ACCESS)`)
  with this input:
  ```c
  typedef struct { UCHAR Features, SectorCount, SectorNumber, CylLow, CylHigh,
                   DriveHead, Command, HostSendsData; } IDEREGS;
  typedef struct { IDEREGS IdeReg; ULONG DataBufferSize; PVOID DataBuffer; } ATA_PASS_THROUGH;
  ```
  The 360 kernel descends from the Xbox kernel, so this is candidate #1. 🧪

Plan:
1. `probe` enumerates `\Device` to get real device names.
2. `probe` sends `IDENTIFY DEVICE` through candidate IOCTLs (only those with a known input
   structure, so a wrong guess fails with an error status rather than doing something unexpected):
   - `0x0004D028` IOCTL_IDE_PASS_THROUGH (Xbox layout)
   - `0x0004D02C` IOCTL_ATA_PASS_THROUGH (NT `ATA_PASS_THROUGH_EX`) — later, if #1 fails
   - `0x0004D014` IOCTL_SCSI_PASS_THROUGH_DIRECT with ATA-16 CDB (`0x85`) — later
3. If IDENTIFY works → `SMART RETURN STATUS` (`B0/DA`), `READ DATA` (`B0/D0`),
   `READ THRESHOLDS` (`B0/D1`). SMART needs `CylLow=0x4F`, `CylHigh=0xC2`.
4. If no IOCTL works → reverse the SATA driver in Ghidra: find the IRP_MJ_DEVICE_CONTROL
   handler of the Harddisk0 device object and the function that builds the boot-time IDENTIFY.

Data notes:
- IDENTIFY / SMART data are 512-byte sectors of little-endian 16-bit words; the 360's CPU is
  big-endian, so parse byte-by-byte. ATA strings (model 27–46, serial 10–19, firmware 23–26)
  have the two bytes of every word swapped.
- SMART table: 30 entries × 12 bytes from offset 2: `id, flags(2), current, worst, raw[6], reserved`.

## Health grades (360Health 0.4.0)

What the colour grades mean, so a report can be read against them.

- **HDD**, as CrystalDiskInfo grades: **bad** if any attribute's current value is at or below its non-zero threshold,
  or `SMART RETURN STATUS` answers `F4/2C` (threshold exceeded); **caution** if the raw value of Reallocated Sectors
  (05), Pending Sectors (C5) or Offline Uncorrectable (C6) is above zero (low 32 bits only: some drives keep other
  numbers in the high bytes); else **good**. No SMART data is **unknown**.
- **Temperatures** — rules of thumb, not SMC limits ❓: CPU, GPU and EDRAM caution from 80 °C and bad from 90 °C;
  the board sensor caution from 60 °C and bad from 70 °C. Console A idles at CPU ~56, GPU ~52, EDRAM ~49, board ~40.
  The SMC's own shutdown temperatures are not known for certain; the thresholds should move once they are.
- **Overall** is the worse of HDD and temperatures; unknown counts as nothing known.

A temperature reading of 0 or above 150 °C is dropped as not a reading.

## 3. DVD drive — planned

`\Device\Cdrom0`, SCSI `INQUIRY` (`0x12`) via `IOCTL_SCSI_PASS_THROUGH_DIRECT` → vendor / model /
firmware (identifies Hitachi / Toshiba-Samsung / BenQ / Lite-On).

## 4. Test plan

Both test consoles run dashboard **2.0.17559** (final Metro). Kernel internals (driver IOCTLs,
offsets) can differ on older kernels, so NXE (2.0.7xxx–2.0.12xxx) and Blades (2.0.2xxx–2.0.6xxx)
stay marked **untested** until someone reports a probe log from them.

| # | Console | Hack | HDD | Access | Goal |
|---|---|---|---|---|---|
| 1 | Test console A | RGH | Stock Microsoft 500 GB | FTP (Aurora); XBDM not running | First run of `probe`: SMC, devices, ATA path |
| 2 | Test console B | DevGL (Zero Fuses) | — | XBDM expected | Confirm the same results on a dev kernel, then use it for debugging |

Step 2 starts only after step 1 gives a clean log (no hang, IDENTIFY matches the drive label).

## 5. Probe results

| Date | Console | Kernel | Finding |
|---|---|---|---|
| 2026-12-08 | A: RGH, stock 500 GB | 2.0.17559.0 | **ATA pass-through works.** See run 1 below |
| 2026-12-08 | A: RGH, stock 500 GB | 2.0.17559.0 | 360Health 0.4.0 UI, live temps and report export work. Run 3 |
| 2026-12-08 | B: DevGL, Samsung 870 EVO SSD | 2.0.17559.0 | Same ATA path works on DevGL and an SSD; composite gives 640x480. Runs 4-5 |
| 2026-12-08 | A: RGH, stock 500 GB | 2.0.17559.0 | 4:3 over HDMI (1024x768): letterboxed, full layout. Run 6 |
| 2026-12-09 | A: RGH, stock 500 GB | 2.0.17559.0 | `SMART READ LOG` works; the HDD has no Device Statistics log. Run 7 |
| 2026-12-09 | B: DevGL, Samsung 870 EVO SSD | 2.0.17559.0 | Device Statistics pages 00 01 04 05 06 07; an 8-page (4 KB) read passes. Run 8 |

### Run 1 — 2026-12-08, console A (RGH, probe 0.2.0)

- Exports resolved by ordinal with `XexGetProcedureAddress`: all six found (41, 217, 222, 229, 342, 344).
- **SMC ✅** — all eight read commands answer. Temps CPU 56.4 / GPU 52.2 / EDRAM 49.3 / board 39.6 °C,
  SMC 2.5, power-on reason 0x11, tray closed, AV 0x1F (HDMI), vertical.
- **Disk handle ✅** — `NtCreateFile("\Device\Harddisk0\Partition0", GENERIC_READ|GENERIC_WRITE)` succeeds;
  `IOCTL_DISK_GET_DRIVE_GEOMETRY` gives 976,773,168 sectors of 512.
- **`IOCTL_IDE_PASS_THROUGH` (0x4D028) ✅** with the original Xbox layout (8-byte IDEREGS, size, pointer;
  data buffer from `MmAllocatePhysicalMemoryEx`), through `NtDeviceIoControlFile` on that handle:
  - `IDENTIFY DEVICE` → ST500LM012 HN-M500MBB (Seagate Momentus SpinPoint M8, a Samsung design Seagate took over), fw 2BA30001, 500.1 GB, SMART supported + enabled.
  - `SMART READ DATA` (B0/D0) and `SMART READ THRESHOLDS` (B0/D1) → full tables (22 attributes).
  - `SMART RETURN STATUS` (B0/DA) → `0xC000016B` when sent **with** a 512-byte buffer. 0.3.0 sends it with none.
- SMART on this drive: 0 reallocated / pending / uncorrectable / CRC; temperature attribute C2 packs
  current/min/max = 36/27/54 °C into raw bytes 0/2/4. Power-On Hours raw = 40 with 1179 power cycles —
  matches CrystalDiskInfo on a PC, so the raw value is plain hours.
- `\Device` holds 39 objects (`Harddisk0`, `CdRom0`, `Mass0..2`, `Mu0/1`, `Flash`, …); `\Device\Harddisk0` holds 12
  (`Partition0/1`, `SystemPartition`, `SystemExtPartition`, `SystemAuxPartition`, `Cache0/1`, …).
  `NtOpenDirectoryObject` / `NtQueryDirectoryObject` follow the original Xbox prototypes.
- Bug: the exit button (Back) did nothing. 0.3.0 polls all four controllers and also takes B.

### Run 2 — 2026-12-08, console A (RGH, probe 0.3.0)

- `SMART RETURN STATUS` with no data buffer ✅: status 0, registers come back as `cyl_low 4F, cyl_high C2`
  (the drive's own "threshold not exceeded"). So the pass-through returns the task-file registers.
- Threshold verdict: GOOD, agreeing with the drive's own status.
- Temperature attribute C2: 37 °C (min 27, max 54). Power-On Hours 40 → 41 between runs.
- Controllers: only slot 0 connected (`XamInputGetState` 0 for pad 0, `0x48F` for 1–3); the exit came from
  controller 1, so the slot was not the 0.2.0 bug; Back being held back by XAM is the likely cause (unconfirmed). B is the
  reliable exit.
- Clean exit: the log ends with `exit: status 0`.

### Run 3 — 2026-12-08, console A (RGH, 360Health 0.4.0)

- Tabs, grades, live temperatures and the X report all worked; the owner saw no problem. Clean exit (`exit: status 0`)
  on B.
- 99 temperature readings in a row, one a second, none failed or implausible. Session: CPU 54.0-57.1, GPU 50.4-54.3,
  EDRAM 47.9-49.6, board 39.6-39.9 °C; CPU and GPU cool down from launch while 360Health runs.
- The report, `360Health-20261208-230300.txt`, matched the log: the same 22 SMART attributes, health GOOD, drive
  self-status PASSED, the serial masked. `localtime` gave the console's local time for its name.
- The display: 1280x720 scaled to the 1920x1080 output.
- Found: the tray state was read once at launch, so opening the tray did not show. 0.4.0's next build reads the tray
  and orientation (`0x0A`, `0x17`) with the temperatures every second, and logs how long SMC queries take, to put a
  number on the cost of polling.
- Second run of that build (log fetched later): the tray goes `closed -> opening -> open -> closing -> closed`, each
  state within the second; the owner saw no other change. 162 temperature readings, none failed.
- **SMC query cost:** 497 queries, **252 us on average, longest 460 us** (`HalSendSMCMessage`, timed with
  `CLOCK_MONOTONIC`). Three queries a second (temperatures, tray, orientation) take about 0.75 ms of each second, under
  5% of one 16.7 ms frame once a second: polling every second costs nothing visible.

### Run 4 — 2026-12-08, console B (DevGL / Zero Fuses, 360Health 0.4.0)

- **The ATA path works on DevGL too**, unchanged: `NtCreateFile` on `Partition0` read+write, `IOCTL_IDE_PASS_THROUGH`
  IDENTIFY, SMART status / data / thresholds all status 0. Drive: Samsung SSD 870 EVO 1TB (SATA SSD in place of the
  stock HDD), fw SVT03B6Q, 1,953,525,168 sectors, self-status PASSED, 15 attributes, health GOOD.
- Samsung's SSD attributes: 05, 09, 0C, B1 (wear leveling), B3, B5, B6, B7, BB, BE (temperature, 31 °C), C3, C7, EB,
  F1 (total LBAs written: 449,996,816 = 230 GB), FC. **BE keeps no lifetime range**: raw bytes 2 and 4 are 0, so 0.4.0
  showed "lifetime 0-0". The range is now shown only when it holds the current value.
- Board: hardware flags `0x00000223`, PCI bridge rev `0x02`, SMC 1.51 (console A: `0x50000227`, `0x90`, SMC 2.5: an
  older board). Temps CPU 67-69, GPU 69-72, EDRAM 66-68, board 40 °C. SMC queries: 211 us on average, longest 302 us.
- **AV pack `0x03` with a composite (RCA) cable.** Free60's list gives composite as `0x43` / `0x4F`, so this SMC
  numbers the packs differently; `0x03` is now named Composite.
- **Display: 640x480 interlaced.** xsdk logs `the output is 640x480, interlaced 1, which 1280x720 isn't tried on`, so
  the title gets a 640x480 frame. 0.4.0's layout assumed 1280x720: drawn at twice the size, it ran off the right and
  bottom, and the TV's overscan crops the edges besides (Aurora overflows the same TV). Fixed by a compact layout for
  outputs below 1280x720: 51 x 19 cells inside the title-safe area (10% in from each edge), with the SMART table on
  its own tab.
- Clean exit (`exit: status 0`); report saved.

### Run 5 — 2026-12-08, console B (DevGL, 360Health 0.4.1 build)

- `ui: 640x480, compact layout`: everything inside the screen on the composite TV, four tabs, the SMART tab scrolls,
  the report saves; the owner saw no problem. 197 SMC queries, 209 us on average, longest 276 us; clean exit.

### Run 6 — 2026-12-08, console A (RGH, 360Health 0.4.1, 4:3 display)

- Dashboard display set to **1024x768, Normal (4:3), HDMI**. xsdk logs `1280x720 scaled to the 1024x768 output`,
  `xsdk_present letterboxes its frames, as the screen is 4:3` and `the line counter reached 960`: the 1280x960 front
  buffer with the frame in the middle. `ui: 1280x720, full layout`.
- On screen: black bars above and below, the picture centred, nothing cut off or squashed; the owner saw no problem
  (Aurora's own UI is letterboxed the same way). Report saved, 104 temperature samples, none failed; 323 SMC
  queries, 248 us on average, longest 458 us; clean exit (`exit: status 0`).

### SMART READ LOG and the Device Statistics log (source: ACS-3)

Checked against the T13 working draft **ACS-3 revision 5** (T13/2161-D, 2013-10-28; published as INCITS 522-2014),
not from memory:

- **Command** (7.48.7, table 134): `SMART READ LOG`, B0h with FEATURE D5h, PIO data-in. COUNT = the number of 512-byte
  log pages; LBA 7:0 (the sector number register) = the log address; LBA 23:8 = C24Fh (cylinder high C2h, low 4Fh,
  the SMART signature). The transfer **always starts at the log's first page, whatever COUNT asks**, so page n is
  read by asking for n + 1 pages; COUNT above the size in the SMART log directory aborts.
- **SMART log directory** (A.3, table A.4): a word at 0 (SMART Logging Version, 0001h with multi-page logs), then
  the page count of log address n at byte 2n. Log 04h: byte 8.
- **Log 04h, Device Statistics** (table A.2): read-only, reachable through both GPL and SMART logging (`GPL,SL`).
- **Statistics** (tables A.7, A.8): one little-endian qword each; bits 63:56 flags (63 supported, 62 valid value,
  61 normalized, 60 supports DSN, 59 monitored condition met), the value in 55:0. Each page starts with a header
  qword: REVISION NUMBER in 15:0 (0 = page not supported), LOG PAGE NUMBER in 23:16. An unsupported page reads as
  512 zero bytes.
- **Page 00h** (table A.9): the number of entries at byte 8, the page numbers from byte 9, ascending.
- **Page 01h, General** (table A.11): 8 power-on resets, 16 power-on hours (31:0), 24 logical sectors written (47:0),
  32 write commands, 40 logical sectors read (47:0), 48 read commands, 56 date and time stamp.
- **Page 05h, Temperature** (table A.15): signed bytes in 7:0; 8 current, 16 / 24 short / long-term average,
  32 highest, 40 lowest (lifetime), ..., 88 specified maximum operating temperature.
- **Page 07h, Solid State Device** (table A.14): 8 Percentage Used Endurance Indicator (7:0); vendor-specific
  estimate, 100 = rated endurance used, may exceed 100, 255 = above 254.
- **IDENTIFY** (7.12.7.70, 7.12.7.79, A.11.5.4): word 169 bit 0 TRIM supported; word 217 nominal media rotation rate,
  0001h non-rotating, 0401h-FFFEh rpm, 0000h not reported.

### Run 7 — 2026-12-09, console A (RGH, SSD-health build, still 0.4.1 in code; HDMI 1080p)

- IDENTIFY word 217 = `0x1518` = **5400 rpm**, TRIM 0: shown as `HDD, 5400 rpm`.
- `SMART READ LOG` of the directory (log 00h, 1 page) ✅ status 0. Version 0001h; pages per log: 01h 1 (summary error
  log), 02h 2 (comprehensive error log), 06h 1 (self-test log), 09h 1 (selective self-test); **log 04h: 0 pages**.
  The 2011 Seagate (Samsung-designed) HDD has **no Device Statistics log**, so page 0 was not read; life used and data
  written show `-`, as the drive has neither page 1 nor an F1 attribute.
- Health GOOD, temperature 42 °C (C2, lifetime 27-54), power-on 42 h. The full layout's 16 rows fit above the footer;
  the owner saw no problem. Report saved; clean exit (`exit: status 0`).

### Run 8 — 2026-12-09, console B (DevGL, SSD-health build, still 0.4.1 in code; composite 640x480)

- Word 217 = `0x0001`, TRIM 1: `SSD (TRIM)`; 512-byte logical sectors (word 106).
- Directory: log 04h has **8 pages**. Page 0 lists **00 01 04 05 06 07** (no 02 free fall, no 03 rotating media).
- **An 8-page read (COUNT 8, 4 KB) through `IOCTL_IDE_PASS_THROUGH` works**: status 0, all eight pages logged. So the
  pass-through is not limited to one sector.
- Values (all with flags `C0` supported + valid; page 7's `E0` also marks it normalized), against the SMART table read
  just before:

  | Statistic | Device Statistics | SMART attribute |
  |---|---|---|
  | Power-on hours (page 1) | 31 | 09 raw 31 ✅ |
  | Power-on resets (page 1) | 12 | 0C raw 12 ✅ |
  | Logical sectors written (page 1) | 450,019,896 = 230.4 GB | F1 raw 450,017,464 ✅ (2,432 sectors apart: F1 lags or was read first) |
  | Logical sectors read (page 1) | 635,137,504 = 325.2 GB | none |
  | Temperature (page 5) | 31 °C, lifetime 29-44 °C, specified maximum 70 °C | BE 31 ✅, no range |
  | Percentage used (page 7) | 0% | B1 normalized 100 → 0% ✅ |

- So F1 counts 512-byte LBAs on this Samsung, as assumed for the fallback. The HDD tab shows `Life used 0%
  (Device Statistics)`, `Data written 230.4 GB (Device Statistics)` and `31 °C (29-44, dev. stats)`; the compact
  layout stayed inside its 51x19 cells; the owner saw no problem. Report saved; clean exit (`exit: status 0`).

**Display modes (xsdk `src/display.c`).** On a progressive output (HDMI, VGA, component 480p/720p/1080p) xsdk draws
1280x720 and the display scaler fills the output, letterboxed on a 4:3 screen (run 6: 1024x768 over HDMI): the full
layout everywhere. On an interlaced one (composite, component 480i/1080i, PAL 576i) it takes the kernel's mode, whose
size only a log shows: 640x480 on NTSC composite. Tested: HDMI 1080p widescreen, HDMI 1024x768 4:3, NTSC composite
480i. Untested: PAL 576i, component 1080i.

### Run 9 — 2026-12-09, consoles A (RGH) and B (DevGL), logging split (docs/logging-design.md)

Release (`360Health.xex`) and debug (`360Health-debug.xex`, `-DHEALTH_DEBUG_LOG=ON`) builds of 0.5.0 + Unreleased,
xsdk `9e6de98f6b5d`. A fake hang trail (`360Health.step` naming `disk: [handle] ATA B0/D5 log 04, 8 pages (fake,
test)`) was put beside the .xex before the first launch on each console.

| Launch | A (RGH, HDD) | B (DevGL, SSD) |
|---|---|---|
| Release, no `debug.txt`, fake trail | amber notice; report `[Diagnostics]` names the fake step, `Diagnostic log: off`; after exit **no `360Health.log` and no `360Health.step`** (the old log too: xsdk truncated it, 360Health deleted it) | same |
| Release + `debug.txt` | 73 lines, 3.7 KB, 0 hex lines, 13 steps, `exit: status 0` | 73 lines, 3.9 KB, 0 hex lines, 15 steps, `exit: status 0` |
| Debug build | 233 lines, 12 KB, 137 hex lines, 21 steps, `exit: status 0` | 497 lines, 27 KB, 393 hex lines, 23 steps, `exit: status 0` |

- `xsdk_log_close()` then `unlink(xsdk_log_path())` at the top of `main` removes `game:\360Health.log` on the
  console (Xenia would ignore the delete).
- IDENTIFY dumps show words 10-19 and 108-111 as `2A`; the drives' full serials (checked against older logs) appear in
  none of the four new logs.
- **The pass-through returns the ATA status and error registers** in the command and features registers: status
  `58h` (DRDY, DSC, DRQ) after IDENTIFY, SMART READ DATA / THRESHOLDS and READ LOG, `50h` after RETURN STATUS (no
  data phase), error `00h`, on both drives.
- The first notice ("Last run stopped at: <step>", red) ran into the button hints at 1080p; the owner read it as an
  error. Now it is amber and short ("Previous run did not finish. X saves a report with details."), the step goes to
  the report, and any status that would overlap the hints replaces them while it shows.
