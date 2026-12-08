// kx.h: kernel exports xsdk does not import, resolved at run time by ordinal.
// Ordinals checked against xenia:src/xenia/kernel/xboxkrnl/xboxkrnl_table.inc.
#ifndef PROBE_KX_H
#define PROBE_KX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "xsdk/kernel.h"

#ifndef OBJ_CASE_INSENSITIVE
#define OBJ_CASE_INSENSITIVE 0x40u
#endif

enum {
	KX_ORD_HAL_SEND_SMC_MESSAGE = 0x029,
	KX_ORD_NT_DEVICE_IO_CONTROL_FILE = 0x0D9,
	KX_ORD_NT_OPEN_DIRECTORY_OBJECT = 0x0DE,
	KX_ORD_NT_QUERY_DIRECTORY_OBJECT = 0x0E5,
	KX_ORD_XBOX_HARDWARE_INFO = 0x156,
	KX_ORD_XBOX_KRNL_VERSION = 0x158,
};

typedef void (*HalSendSMCMessage_t)(const void *request16, void *reply16);
typedef NTSTATUS (*NtDeviceIoControlFile_t)(HANDLE file, HANDLE event, void *apc_routine, void *apc_context,
	IO_STATUS_BLOCK *io_status, uint32_t code, void *input, uint32_t input_bytes, void *output, uint32_t output_bytes);
// Original Xbox prototypes; not in Xenia, so unconfirmed on the 360: the probe calls them last.
typedef NTSTATUS (*NtOpenDirectoryObject_t)(HANDLE *directory, const OBJECT_ATTRIBUTES *attributes);
typedef NTSTATUS (*NtQueryDirectoryObject_t)(HANDLE directory, void *buffer, uint32_t length_bytes, uint32_t restart,
	uint32_t *context, uint32_t *returned_bytes);

typedef struct {
	uint16_t major, minor, build, qfe;
} KX_KRNL_VERSION;

typedef struct {
	uint32_t flags;
	uint8_t number_of_processors;
	uint8_t pci_bridge_revision_id;
	uint8_t reserved[6];
	uint16_t bldr_magic;
	uint16_t bldr_flags;
} KX_HARDWARE_INFO;

typedef struct {
	HalSendSMCMessage_t hal_send_smc_message;
	NtDeviceIoControlFile_t nt_device_io_control_file;
	NtOpenDirectoryObject_t nt_open_directory_object;
	NtQueryDirectoryObject_t nt_query_directory_object;
	const KX_HARDWARE_INFO *hardware_info;
	const KX_KRNL_VERSION *krnl_version;
} KX;

extern KX kx;

// Resolves every export, logging each address; false if xboxkrnl.exe can't be found.
bool kx_resolve(void);

// Fills an ANSI_STRING over a C string.
void kx_ansi(ANSI_STRING *string, const char *text);

// Writes length bytes to the log as a hex dump.
void kx_log_hex(const void *data, size_t length);

#endif
