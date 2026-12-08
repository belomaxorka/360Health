// Lists kernel object directories. The prototypes are the original Xbox's and unconfirmed on the 360, so main.c runs
// this stage last: a crash here loses nothing the other stages found.
#include <stdint.h>
#include <string.h>

#include "kx.h"
#include "report.h"
#include "xsdk/log.h"

typedef struct {
	ANSI_STRING name;
	uint32_t type; // object type tag, e.g. 'Devi'
} OBJECT_DIRECTORY_INFORMATION;

static void list_directory(const char *path)
{
	ANSI_STRING name;
	kx_ansi(&name, path);
	const OBJECT_ATTRIBUTES attributes = { 0, &name, OBJ_CASE_INSENSITIVE };
	HANDLE directory = 0;
	NTSTATUS status = kx.nt_open_directory_object(&directory, &attributes);
	xsdk_log_write("devices: open %s: 0x%08X", path, (unsigned)status);
	if (!NT_SUCCESS(status))
		return;

	static uint8_t buffer[0x200] __attribute__((aligned(8)));
	uint32_t context = 0;
	int count = 0;
	for (; count < 256; count++) {
		uint32_t returned = 0;
		memset(buffer, 0, sizeof buffer);
		status = kx.nt_query_directory_object(directory, buffer, sizeof buffer, count == 0, &context, &returned);
		if (!NT_SUCCESS(status))
			break;
		const OBJECT_DIRECTORY_INFORMATION *info = (const OBJECT_DIRECTORY_INFORMATION *)buffer;
		char entry[96];
		size_t length = info->name.length;
		const uint8_t *text = (const uint8_t *)info->name.pointer;
		// Trust the name only if it lies inside our buffer.
		if (length >= sizeof entry || text < buffer || text + length > buffer + sizeof buffer)
			length = 0;
		memcpy(entry, text, length);
		entry[length] = 0;
		const uint32_t type = info->type;
		xsdk_log_write("devices:   %-32s type %c%c%c%c (0x%08X)", entry, (char)(type >> 24), (char)(type >> 16),
			(char)(type >> 8), (char)type, (unsigned)type);
	}
	xsdk_log_write("devices: %s: %d entries, ended with 0x%08X", path, count, (unsigned)status);
	report("Objects in %s: %d", path, count);
	NtClose(directory);
}

void probe_devices(void)
{
	if (!kx.nt_open_directory_object || !kx.nt_query_directory_object) {
		report("Devices: directory exports not found");
		return;
	}
	list_directory("\\Device");
	list_directory("\\Device\\Harddisk0");
}
