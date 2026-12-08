// kernel.h — xboxkrnl.exe exports not declared by the XDK headers.
// Prototypes follow the public homebrew headers (xkelib / LaunchCode / XeUnshackle).
// Our own type names (XH_*) avoid clashes with whatever the XDK already defines.
#pragma once
#include <xtl.h>

typedef LONG XH_NTSTATUS;
#define XH_SUCCESS(s) ((XH_NTSTATUS)(s) >= 0)

typedef struct _XH_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PCHAR  Buffer;
} XH_STRING, *PXH_STRING;

// Xbox 360 OBJECT_ATTRIBUTES (ANSI names, no SecurityDescriptor fields).
typedef struct _XH_OBJECT_ATTRIBUTES {
    HANDLE      RootDirectory;
    PXH_STRING  ObjectName;
    ULONG       Attributes;
} XH_OBJECT_ATTRIBUTES, *PXH_OBJECT_ATTRIBUTES;

typedef struct _XH_IO_STATUS_BLOCK {
    union { XH_NTSTATUS Status; PVOID Pointer; };
    ULONG_PTR Information;
} XH_IO_STATUS_BLOCK, *PXH_IO_STATUS_BLOCK;

typedef struct _XH_OBJECT_DIRECTORY_INFORMATION {
    XH_STRING Name;
    ULONG     Type;     // object type tag, e.g. 'Devi' = 0x69766544
} XH_OBJECT_DIRECTORY_INFORMATION, *PXH_OBJECT_DIRECTORY_INFORMATION;

typedef struct _XH_KRNL_VERSION {
    WORD Major, Minor, Build, Qfe;
} XH_KRNL_VERSION, *PXH_KRNL_VERSION;

typedef struct _XH_HARDWARE_INFO {
    DWORD Flags;
    BYTE  NumberOfProcessors;
    BYTE  PCIBridgeRevisionID;
    BYTE  Reserved[6];
    WORD  BldrMagic;
    WORD  BldrFlags;
} XH_HARDWARE_INFO, *PXH_HARDWARE_INFO;

#define XH_OBJ_CASE_INSENSITIVE         0x40
#define XH_GENERIC_READ                 0x80000000
#define XH_GENERIC_WRITE                0x40000000
#define XH_SYNCHRONIZE                  0x00100000
#define XH_FILE_SHARE_READ              0x00000001
#define XH_FILE_SHARE_WRITE             0x00000002
#define XH_FILE_SYNCHRONOUS_IO_NONALERT 0x00000020
#define XH_DIRECTORY_QUERY              0x0001
#define XH_DIRECTORY_TRAVERSE           0x0002

extern "C" {
    // #41
    VOID NTAPI HalSendSMCMessage(LPVOID pCommandBuffer, LPVOID pRecvBuffer);

    VOID NTAPI RtlInitAnsiString(PXH_STRING Dest, const CHAR* Source);

    XH_NTSTATUS NTAPI NtOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess,
        PXH_OBJECT_ATTRIBUTES ObjectAttributes, PXH_IO_STATUS_BLOCK IoStatusBlock,
        ULONG ShareAccess, ULONG OpenOptions);

    // #217
    XH_NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE FileHandle, HANDLE Event,
        PVOID ApcRoutine, PVOID ApcContext, PXH_IO_STATUS_BLOCK IoStatusBlock,
        ULONG IoControlCode, PVOID InputBuffer, ULONG InputBufferLength,
        PVOID OutputBuffer, ULONG OutputBufferLength);

    XH_NTSTATUS NTAPI NtClose(HANDLE Handle);

    // #222 / #229 — prototypes follow the original Xbox kernel (🧪 verify on 360).
    XH_NTSTATUS NTAPI NtOpenDirectoryObject(PHANDLE DirectoryHandle,
        PXH_OBJECT_ATTRIBUTES ObjectAttributes);
    XH_NTSTATUS NTAPI NtQueryDirectoryObject(HANDLE DirectoryHandle, PVOID Buffer,
        ULONG Length, BOOLEAN RestartScan, PULONG Context, PULONG ReturnLength);

    // Exported data: #342 / #344
    extern PXH_HARDWARE_INFO XboxHardwareInfo;
    extern PXH_KRNL_VERSION  XboxKrnlVersion;
}

// Opens a kernel object path such as "\\Device\\Harddisk0\\Partition0".
inline XH_NTSTATUS XhOpen(const char* path, ACCESS_MASK access, HANDLE* out)
{
    XH_STRING name;
    XH_OBJECT_ATTRIBUTES oa;
    XH_IO_STATUS_BLOCK iosb;
    RtlInitAnsiString(&name, path);
    oa.RootDirectory = NULL;
    oa.ObjectName = &name;
    oa.Attributes = XH_OBJ_CASE_INSENSITIVE;
    return NtOpenFile(out, access | XH_SYNCHRONIZE, &oa, &iosb,
                      XH_FILE_SHARE_READ | XH_FILE_SHARE_WRITE,
                      XH_FILE_SYNCHRONOUS_IO_NONALERT);
}
