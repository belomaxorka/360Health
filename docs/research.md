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
| — | — | — | waiting for the first `probe.log` |
