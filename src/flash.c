// Reads which boot image the console runs: the flash header and the CB headers from \Device\Flash, opened for reading
// only, as DashLaunch's installer does it (installer/usvr nand.cpp, enumImageType) but with nothing written, no
// hypervisor call and no secret read. Every read passes flash_read_allowed (flash_parse.c) first: the header at 0 and
// the 16-byte CB_A and CB_B headers, never the keyvault or the SMC image.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "flash_parse.h"
#include "health.h"
#include "hlog.h"
#include "kx.h"

static const char *const FLASH_PATH = "\\Device\\Flash";

static bool read_at(HANDLE handle, const FlashLayout *layout, uint32_t offset, uint32_t bytes, uint8_t *buffer,
	FlashInfo *flash)
{
	if (!flash_read_allowed(layout, offset, bytes)) {
		snprintf(flash->error, sizeof flash->error, "flash read at 0x%X (%u bytes) refused: not on the read list",
			(unsigned)offset, (unsigned)bytes);
		HLOG_E("flash: %s", flash->error);
		return false;
	}
	hlog_step("flash: read 0x%X, %u bytes", (unsigned)offset, (unsigned)bytes);
	memset(buffer, 0, bytes);
	IO_STATUS_BLOCK io_status = { 0 };
	const uint64_t position = offset;
	const NTSTATUS status = NtReadFile(handle, 0, NULL, NULL, &io_status, buffer, bytes, &position);
	HLOG_T("flash: read 0x%X, %u bytes: 0x%08X, %u returned", (unsigned)offset, (unsigned)bytes, (unsigned)status,
		(unsigned)io_status.information);
	if (!NT_SUCCESS(status) || io_status.information != bytes) {
		snprintf(flash->error, sizeof flash->error, "flash read at 0x%X failed: 0x%08X, %u bytes", (unsigned)offset,
			(unsigned)status, (unsigned)io_status.information);
		HLOG_E("flash: %s", flash->error);
		return false;
	}
	return true;
}

static void read_images(HANDLE handle, FlashInfo *flash)
{
	uint8_t header[FLASH_HEADER_BYTES];
	if (!read_at(handle, NULL, 0, sizeof header, header, flash))
		return;
	// Copyright, offsets and sizes only: no key, no serial.
	hlog_hex(header, sizeof header);
	FlashLayout layout;
	if (!flash_parse_header(header, &layout)) {
		snprintf(flash->error, sizeof flash->error, "not a flash header (magic %02X%02X)", header[0], header[1]);
		HLOG_E("flash: %s", flash->error);
		return;
	}
	HLOG_I("flash: CB at 0x%X, keyvault at 0x%X (%u bytes, not read), SMC at 0x%X (%u bytes, not read)",
		(unsigned)layout.cb_offset, (unsigned)layout.kv_offset, (unsigned)layout.kv_bytes,
		(unsigned)layout.smc_offset, (unsigned)layout.smc_bytes);

	uint8_t raw[FLASH_BLDR_BYTES];
	FlashBootloader cb;
	if (!read_at(handle, &layout, layout.cb_offset, sizeof raw, raw, flash))
		return;
	if (!flash_parse_bootloader(raw, &cb)) {
		snprintf(flash->error, sizeof flash->error, "no CB at 0x%X (magic %04X)", (unsigned)layout.cb_offset,
			cb.magic);
		HLOG_E("flash: %s", flash->error);
		return;
	}
	flash->read = true;
	flash->cb_build = cb.build;
	flash->cb_flags = cb.flags;
	flash->type = flash_boot_type(cb.build, cb.flags, 0);
	HLOG_I("flash: CB_A %u.%u, flags 0x%04X, size 0x%X: %s, built for %s", cb.build, cb.qfe, cb.flags,
		(unsigned)cb.size, boot_type_name(flash->type), flash_cb_board(cb.build));

	flash_note_cb(&layout, &cb);
	if (!layout.cbb_offset)
		return;
	FlashBootloader cbb;
	// A CB_B that can't be read leaves the CB_A's answer standing; the error says why it is missing.
	if (!read_at(handle, &layout, layout.cbb_offset, sizeof raw, raw, flash))
		return;
	if (!flash_parse_bootloader(raw, &cbb)) {
		snprintf(flash->error, sizeof flash->error, "no CB_B at 0x%X (magic %04X)", (unsigned)layout.cbb_offset,
			cbb.magic);
		HLOG_E("flash: %s", flash->error);
		return;
	}
	flash->cbb_build = cbb.build;
	flash->type = flash_boot_type(cb.build, cb.flags, cbb.build);
	HLOG_I("flash: CB_B %u.%u, flags 0x%04X, size 0x%X: %s", cbb.build, cbb.qfe, cbb.flags, (unsigned)cbb.size,
		boot_type_name(flash->type));
}

void flash_read(FlashInfo *flash)
{
	memset(flash, 0, sizeof *flash);
	ANSI_STRING name;
	kx_ansi(&name, FLASH_PATH);
	const OBJECT_ATTRIBUTES attributes = { 0, &name, OBJ_CASE_INSENSITIVE };
	IO_STATUS_BLOCK io_status = { 0 };
	HANDLE handle = 0;
	hlog_step("flash: open %s", FLASH_PATH);
	// Read access only: NtReadFile checks it, and nothing here could write.
	const NTSTATUS status = NtCreateFile(&handle, (uint32_t)GENERIC_READ | SYNCHRONIZE, &attributes, &io_status, NULL,
		0, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
	HLOG_T("flash: open %s (read): 0x%08X", FLASH_PATH, (unsigned)status);
	if (!NT_SUCCESS(status)) {
		snprintf(flash->error, sizeof flash->error, "could not open the flash: 0x%08X", (unsigned)status);
		HLOG_E("flash: %s", flash->error);
		return;
	}
	read_images(handle, flash);
	NtClose(handle);
}

// DashLaunch's exported block (dll/exports.h, ldata): ID 'DL30' at 0, then two 260-byte paths, then the version.
enum {
	DASHLAUNCH_ORDINAL_LDAT = 1,
	DASHLAUNCH_ID = 0x444C3330, // 'DL30'
	LDAT_VERSION_OFFSET = 528,
};

void dashlaunch_read(DashLaunchInfo *dashlaunch)
{
	memset(dashlaunch, 0, sizeof *dashlaunch);
	hlog_step("dashlaunch: look for launch.xex");
	HANDLE module = 0;
	if (XexGetModuleHandle("launch.xex", &module) != 0 || !module) {
		HLOG_I("dashlaunch: launch.xex not loaded");
		return;
	}
	void *address = NULL;
	const NTSTATUS status = XexGetProcedureAddress(module, DASHLAUNCH_ORDINAL_LDAT, &address);
	if (!NT_SUCCESS(status) || !address) {
		HLOG_E("dashlaunch: launch.xex has no ordinal 1: 0x%08X", (unsigned)status);
		return;
	}
	const uint8_t *ldat = address;
	uint32_t id;
	memcpy(&id, ldat, sizeof id);
	if (id != DASHLAUNCH_ID) {
		HLOG_E("dashlaunch: ordinal 1 at 0x%08X is not DashLaunch's block (ID 0x%08X)", (unsigned)(uintptr_t)address,
			(unsigned)id);
		return;
	}
	uint16_t version[4];
	memcpy(version, ldat + LDAT_VERSION_OFFSET, sizeof version);
	*dashlaunch = (DashLaunchInfo){ true, version[0], version[1], version[2], version[3] };
	HLOG_I("dashlaunch: %u.%02u (build %u), patches for kernel %u", dashlaunch->major, dashlaunch->minor,
		dashlaunch->svn, dashlaunch->target_kernel);
}
