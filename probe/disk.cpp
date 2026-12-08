// disk.cpp — find a way to send read-only ATA commands to the internal HDD.
#include "probe.h"
#include "kernel.h"
#include "log.h"
#include <stdio.h>

// ---------------------------------------------------------------- ATA whitelist
#define ATA_IDENTIFY        0xEC
#define ATA_SMART           0xB0
#define SMART_READ_DATA     0xD0
#define SMART_READ_THRESH   0xD1
#define SMART_RETURN_STATUS 0xDA

// The only commands this program may ever send to the drive.
static bool IsAllowed(BYTE command, BYTE feature)
{
    if (command == ATA_IDENTIFY) return true;
    if (command == ATA_SMART)
        return feature == SMART_READ_DATA || feature == SMART_READ_THRESH ||
               feature == SMART_RETURN_STATUS;
    return false;
}

// ---------------------------------------------------------------- Xbox IDE pass-through
// Original Xbox layout of IOCTL_IDE_PASS_THROUGH.
#define IOCTL_IDE_PASS_THROUGH          0x0004D028
#define IOCTL_DISK_GET_DRIVE_GEOMETRY   0x00070000

#pragma pack(push, 1)
typedef struct {
    BYTE Features, SectorCount, SectorNumber, CylLow, CylHigh, DriveHead, Command, HostSendsData;
} IDEREGS;
#pragma pack(pop)

typedef struct {
    IDEREGS IdeReg;
    ULONG   DataBufferSize;
    PVOID   DataBuffer;
} XBOX_ATA_PASS_THROUGH;

static BYTE* g_sector;   // 512-byte physically contiguous buffer (DMA-safe)

static XH_NTSTATUS AtaXbox(HANDLE disk, BYTE command, BYTE feature, BYTE* out512, IDEREGS* regsOut)
{
    if (!IsAllowed(command, feature)) {
        Log("    REFUSED: ATA %02X/%02X is not on the read-only whitelist", command, feature);
        return (XH_NTSTATUS)0xC0000022; // STATUS_ACCESS_DENIED
    }
    XBOX_ATA_PASS_THROUGH apt;
    memset(&apt, 0, sizeof(apt));
    apt.IdeReg.Features = feature;
    apt.IdeReg.SectorCount = 1;
    apt.IdeReg.SectorNumber = 1;
    apt.IdeReg.DriveHead = 0xA0;
    apt.IdeReg.Command = command;
    apt.IdeReg.HostSendsData = 0;   // drive -> host only
    if (command == ATA_SMART) {
        apt.IdeReg.CylLow = 0x4F;    // SMART signature
        apt.IdeReg.CylHigh = 0xC2;
    }
    apt.DataBufferSize = 512;
    apt.DataBuffer = g_sector;
    memset(g_sector, 0, 512);

    XH_IO_STATUS_BLOCK iosb;
    memset(&iosb, 0, sizeof(iosb));
    XH_NTSTATUS st = NtDeviceIoControlFile(disk, NULL, NULL, NULL, &iosb,
        IOCTL_IDE_PASS_THROUGH, &apt, sizeof(apt), &apt, sizeof(apt));
    Log("    IOCTL 0x%08X ATA %02X/%02X -> status 0x%08X, iosb 0x%08X info %u",
        IOCTL_IDE_PASS_THROUGH, command, feature, st, iosb.Status, (unsigned)iosb.Information);
    if (regsOut) *regsOut = apt.IdeReg;
    if (out512) memcpy(out512, g_sector, 512);
    return st;
}

// ---------------------------------------------------------------- parsing helpers
static WORD W(const BYTE* s, int word) { return (WORD)(s[word * 2] | (s[word * 2 + 1] << 8)); }

static void AtaString(const BYTE* s, int firstWord, int words, char* out)
{
    int n = 0;
    for (int w = 0; w < words; w++) {
        out[n++] = (char)s[(firstWord + w) * 2 + 1];
        out[n++] = (char)s[(firstWord + w) * 2];
    }
    out[n] = 0;
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == 0)) out[--n] = 0;
    char* p = out; while (*p == ' ') p++;
    if (p != out) memmove(out, p, strlen(p) + 1);
}

static bool LooksLikeIdentify(const BYTE* s)
{
    char model[41];
    AtaString(s, 27, 20, model);
    if (!model[0]) return false;
    for (const char* p = model; *p; p++) if (*p < 0x20 || *p > 0x7E) return false;
    return true;
}

static void PrintIdentify(const BYTE* s)
{
    char model[41], serial[21], fw[9];
    AtaString(s, 27, 20, model);
    AtaString(s, 10, 10, serial);
    AtaString(s, 23, 4, fw);
    unsigned long long lba48 = (unsigned long long)W(s, 100) | ((unsigned long long)W(s, 101) << 16) |
                               ((unsigned long long)W(s, 102) << 32) | ((unsigned long long)W(s, 103) << 48);
    unsigned long lba28 = W(s, 60) | ((unsigned long)W(s, 61) << 16);
    unsigned long long sectors = lba48 ? lba48 : lba28;
    Log("    Model:    %s", model);
    Log("    Serial:   %s", serial);
    Log("    Firmware: %s", fw);
    Log("    Sectors:  %llu (%.1f GB)", sectors, (double)sectors * 512.0 / 1e9);
    Log("    SMART supported: %s, enabled: %s",
        (W(s, 82) & 1) ? "yes" : "no", (W(s, 85) & 1) ? "yes" : "no");
}

static const char* SmartName(BYTE id)
{
    switch (id) {
    case 0x01: return "Raw Read Error Rate";
    case 0x03: return "Spin-Up Time";
    case 0x04: return "Start/Stop Count";
    case 0x05: return "Reallocated Sectors Count";
    case 0x07: return "Seek Error Rate";
    case 0x09: return "Power-On Hours";
    case 0x0A: return "Spin Retry Count";
    case 0x0C: return "Power Cycle Count";
    case 0xBB: return "Reported Uncorrectable Errors";
    case 0xBC: return "Command Timeout";
    case 0xBD: return "High Fly Writes";
    case 0xBE: return "Airflow Temperature";
    case 0xBF: return "G-Sense Error Rate";
    case 0xC0: return "Power-off Retract Count";
    case 0xC1: return "Load/Unload Cycle Count";
    case 0xC2: return "Temperature";
    case 0xC4: return "Reallocation Event Count";
    case 0xC5: return "Current Pending Sector Count";
    case 0xC6: return "Offline Uncorrectable";
    case 0xC7: return "UltraDMA CRC Error Count";
    case 0xDF: return "Load/Unload Retry Count";
    default:   return "";
    }
}

static void PrintSmart(const BYTE* data, const BYTE* thresh)
{
    Log("    ID  Name                            Cur Wst Thr  Raw");
    for (int i = 0; i < 30; i++) {
        const BYTE* a = data + 2 + i * 12;
        if (a[0] == 0) continue;
        BYTE thr = 0;
        if (thresh) {
            for (int j = 0; j < 30; j++) {
                const BYTE* t = thresh + 2 + j * 12;
                if (t[0] == a[0]) { thr = t[1]; break; }
            }
        }
        unsigned long long raw = 0;
        for (int b = 5; b >= 0; b--) raw = (raw << 8) | a[5 + b];
        Log("    %02X  %-31s %3u %3u %3u  %llu", a[0], SmartName(a[0]), a[3], a[4], thr, raw);
    }
}

// ---------------------------------------------------------------- stages
static void ProbeGeometry(HANDLE disk)
{
    BYTE geo[32];
    memset(geo, 0, sizeof(geo));
    XH_IO_STATUS_BLOCK iosb;
    XH_NTSTATUS st = NtDeviceIoControlFile(disk, NULL, NULL, NULL, &iosb,
        IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, geo, sizeof(geo));
    Log("  GET_DRIVE_GEOMETRY -> status 0x%08X, info %u", st, (unsigned)iosb.Information);
    if (XH_SUCCESS(st)) LogHex(geo, sizeof(geo));
}

static void ProbeAta(HANDLE disk)
{
    BYTE identify[512], data[512], thresh[512];
    IDEREGS regs;

    Log("  [IDE_PASS_THROUGH] IDENTIFY DEVICE");
    XH_NTSTATUS st = AtaXbox(disk, ATA_IDENTIFY, 0, identify, &regs);
    if (!XH_SUCCESS(st)) return;
    LogHex(identify, 512);
    if (!LooksLikeIdentify(identify)) {
        Log("    status OK but data does not look like IDENTIFY — stopping here");
        return;
    }
    PrintIdentify(identify);

    Log("  [IDE_PASS_THROUGH] SMART RETURN STATUS");
    if (XH_SUCCESS(AtaXbox(disk, ATA_SMART, SMART_RETURN_STATUS, NULL, &regs))) {
        Log("    regs after: CylLow=%02X CylHigh=%02X", regs.CylLow, regs.CylHigh);
        if (regs.CylLow == 0x4F && regs.CylHigh == 0xC2)      Log("    Health: PASSED");
        else if (regs.CylLow == 0xF4 && regs.CylHigh == 0x2C) Log("    Health: FAILING (threshold exceeded)");
        else Log("    Health: unknown (driver may not return registers)");
    }

    Log("  [IDE_PASS_THROUGH] SMART READ DATA");
    bool haveData = XH_SUCCESS(AtaXbox(disk, ATA_SMART, SMART_READ_DATA, data, NULL));
    if (haveData) LogHex(data, 512);

    Log("  [IDE_PASS_THROUGH] SMART READ THRESHOLDS");
    bool haveThresh = XH_SUCCESS(AtaXbox(disk, ATA_SMART, SMART_READ_THRESH, thresh, NULL));
    if (haveThresh) LogHex(thresh, 512);

    if (haveData) PrintSmart(data, haveThresh ? thresh : NULL);
}

void ProbeDisk()
{
    LogSection("Hard disk");

    g_sector = (BYTE*)XPhysicalAlloc(4096, MAXULONG_PTR, 4096, PAGE_READWRITE);
    if (!g_sector) { Log("  XPhysicalAlloc failed"); return; }

    static const char* paths[] = {
        "\\Device\\Harddisk0\\Partition0",
        "\\Device\\Harddisk0\\Partition1",
    };
    for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        Log("");
        Log("  -- %s", paths[i]);
        HANDLE h = NULL;
        // The Xbox pass-through IOCTL is declared with read+write access, so the handle
        // needs both. Nothing is ever written: only whitelisted read commands are sent.
        XH_NTSTATUS st = XhOpen(paths[i], XH_GENERIC_READ | XH_GENERIC_WRITE, &h);
        Log("  open (read|write) -> 0x%08X", st);
        if (!XH_SUCCESS(st)) {
            st = XhOpen(paths[i], XH_GENERIC_READ, &h);
            Log("  open (read) -> 0x%08X", st);
            if (!XH_SUCCESS(st)) continue;
        }
        ProbeGeometry(h);
        ProbeAta(h);
        NtClose(h);
    }

    XPhysicalFree(g_sector);
    g_sector = NULL;
}
