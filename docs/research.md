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
- Second run of that build: the tray state follows the tray within the second, and the owner saw no other change.
  The log with the SMC timings was not fetched (FTP down); the next run on a console should collect it.
