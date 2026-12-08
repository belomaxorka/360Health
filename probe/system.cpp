// system.cpp — kernel info and object directory enumeration.
#include "probe.h"
#include "kernel.h"
#include "log.h"

void ProbeSystem()
{
    LogSection("System");
    if (XboxKrnlVersion)
        Log("  Kernel: %u.%u.%u.%u", XboxKrnlVersion->Major, XboxKrnlVersion->Minor,
            XboxKrnlVersion->Build, XboxKrnlVersion->Qfe);
    if (XboxHardwareInfo) {
        Log("  HardwareInfo: Flags=0x%08X CPUs=%u PCIBridgeRev=0x%02X BldrMagic=0x%04X BldrFlags=0x%04X",
            XboxHardwareInfo->Flags, XboxHardwareInfo->NumberOfProcessors,
            XboxHardwareInfo->PCIBridgeRevisionID, XboxHardwareInfo->BldrMagic,
            XboxHardwareInfo->BldrFlags);
        LogHex(XboxHardwareInfo, sizeof(XH_HARDWARE_INFO));
    }
}

static void ListDirectory(const char* path)
{
    XH_STRING name;
    XH_OBJECT_ATTRIBUTES oa;
    HANDLE dir = NULL;

    RtlInitAnsiString(&name, path);
    oa.RootDirectory = NULL;
    oa.ObjectName = &name;
    oa.Attributes = XH_OBJ_CASE_INSENSITIVE;

    XH_NTSTATUS st = NtOpenDirectoryObject(&dir, &oa);
    Log("  %s: open status 0x%08X", path, st);
    if (!XH_SUCCESS(st)) return;

    // Buffer large enough for the info struct plus the name that follows it.
    BYTE buf[0x200];
    ULONG context = 0;
    for (int i = 0; i < 256; i++) {
        ULONG ret = 0;
        memset(buf, 0, sizeof(buf));
        st = NtQueryDirectoryObject(dir, buf, sizeof(buf), (BOOLEAN)(i == 0), &context, &ret);
        if (!XH_SUCCESS(st)) {
            Log("  end (status 0x%08X) after %d entries", st, i);
            break;
        }
        PXH_OBJECT_DIRECTORY_INFORMATION info = (PXH_OBJECT_DIRECTORY_INFORMATION)buf;
        char nm[128];
        unsigned len = info->Name.Length;
        if (len >= sizeof(nm)) len = sizeof(nm) - 1;
        // Only trust the name pointer if it points inside our buffer.
        const BYTE* p = (const BYTE*)info->Name.Buffer;
        if (p >= buf && p + len <= buf + sizeof(buf)) memcpy(nm, p, len);
        else len = 0;
        nm[len] = 0;
        ULONG t = info->Type;
        Log("    [%3d] %-32s type=%c%c%c%c (0x%08X)", i, nm,
            (char)(t & 0xFF), (char)((t >> 8) & 0xFF), (char)((t >> 16) & 0xFF),
            (char)((t >> 24) & 0xFF), t);
    }
    NtClose(dir);
}

void ProbeDevices()
{
    LogSection("Object directories");
    ListDirectory("\\Device");
    ListDirectory("\\Device\\Harddisk0");
}
