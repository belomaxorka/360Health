#include "kx.h"

#include <stdio.h>
#include <string.h>

#include "xsdk/log.h"

KX kx;

static void *resolve(HANDLE module, uint32_t ordinal, const char *name)
{
	void *address = NULL;
	const NTSTATUS status = XexGetProcedureAddress(module, ordinal, &address);
	if (!NT_SUCCESS(status) || !address) {
		xsdk_log_write("kx: %s (ordinal 0x%03X) not found: 0x%08X", name, (unsigned)ordinal, (unsigned)status);
		return NULL;
	}
	xsdk_log_write("kx: %s (ordinal 0x%03X) at 0x%08X", name, (unsigned)ordinal, (unsigned)(uintptr_t)address);
	return address;
}

bool kx_resolve(void)
{
	HANDLE module = 0;
	const uint32_t result = XexGetModuleHandle("xboxkrnl.exe", &module);
	if (result != 0 || !module) {
		xsdk_log_write("kx: XexGetModuleHandle(xboxkrnl.exe) failed: 0x%08X", (unsigned)result);
		return false;
	}
	kx.hal_send_smc_message = (HalSendSMCMessage_t)resolve(module, KX_ORD_HAL_SEND_SMC_MESSAGE, "HalSendSMCMessage");
	kx.nt_device_io_control_file =
		(NtDeviceIoControlFile_t)resolve(module, KX_ORD_NT_DEVICE_IO_CONTROL_FILE, "NtDeviceIoControlFile");
	kx.nt_open_directory_object =
		(NtOpenDirectoryObject_t)resolve(module, KX_ORD_NT_OPEN_DIRECTORY_OBJECT, "NtOpenDirectoryObject");
	kx.nt_query_directory_object =
		(NtQueryDirectoryObject_t)resolve(module, KX_ORD_NT_QUERY_DIRECTORY_OBJECT, "NtQueryDirectoryObject");
	kx.hardware_info = (const KX_HARDWARE_INFO *)resolve(module, KX_ORD_XBOX_HARDWARE_INFO, "XboxHardwareInfo");
	kx.krnl_version = (const KX_KRNL_VERSION *)resolve(module, KX_ORD_XBOX_KRNL_VERSION, "XboxKrnlVersion");
	return true;
}

void kx_ansi(ANSI_STRING *string, const char *text)
{
	const size_t length = strlen(text);
	string->length = (uint16_t)length;
	string->maximum_length = (uint16_t)(length + 1);
	string->pointer = text;
}

void kx_log_hex(const void *data, size_t length)
{
	const unsigned char *bytes = data;
	for (size_t offset = 0; offset < length; offset += 16) {
		char line[16 * 3 + 16 + 16];
		int n = snprintf(line, sizeof line, "  %04X:", (unsigned)offset);
		for (size_t i = 0; i < 16 && offset + i < length; i++)
			n += snprintf(line + n, sizeof line - (size_t)n, " %02X", bytes[offset + i]);
		xsdk_log_write("%s", line);
	}
}
