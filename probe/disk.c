// Reads the internal hard drive's identity and SMART data with read-only ATA commands. This file does the I/O; the
// parsing and grading are ata_parse.c's.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ata_parse.h"
#include "health.h"
#include "kx.h"
#include "hlog.h"

enum {
	// The original Xbox's CTL_CODE(IOCTL_SCSI_BASE, 0x040A, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS).
	IOCTL_IDE_PASS_THROUGH = 0x0004D028,
	IOCTL_DISK_GET_DRIVE_GEOMETRY = 0x00070000,
};

typedef struct {
	uint8_t features, sector_count, sector_number, cyl_low, cyl_high, drive_head, command, host_sends_data;
} IDEREGS;

// The original Xbox's ATA_PASS_THROUGH: 16 bytes with 32-bit pointers.
typedef struct {
	IDEREGS registers;
	uint32_t data_bytes;
	void *data;
} IDE_PASS_THROUGH;

static uint8_t *sector; // physically contiguous, for DMA

// Where a request goes: a file handle (NtDeviceIoControlFile) or, when object is set, straight to the device object
// (IoSynchronousDeviceIoControlRequest), the way xsdk's probe_hdd_security talks to the disk.
typedef struct {
	HANDLE handle;
	uint32_t object;
	const char *name;
} DISK;

static NTSTATUS disk_ioctl(const DISK *disk, uint32_t code, void *input, uint32_t input_bytes, void *output,
	uint32_t output_bytes, uint32_t *returned)
{
	if (disk->object)
		return IoSynchronousDeviceIoControlRequest(code, disk->object, input, input_bytes, output, output_bytes,
			returned);
	IO_STATUS_BLOCK io_status = { 0 };
	const NTSTATUS status = kx.nt_device_io_control_file(disk->handle, 0, NULL, NULL, &io_status, code, input,
		input_bytes, output, output_bytes);
	if (returned)
		*returned = io_status.information;
	return status;
}

// Sends one command; out gets pages * 512 bytes. For SMART READ LOG, log_address and pages fill the task file:
// ACS-3 r5 (T13/2161-D revision 5) table 134 puts the log address in LBA 7:0 (sector number), C24Fh in LBA 23:8
// (cylinder high / low) and the number of 512-byte pages in COUNT, and 7.48.7 says the transfer always starts at the
// log's first page, whatever COUNT asks: page n is read by asking for n + 1 pages.
static NTSTATUS ata_send(const DISK *disk, uint8_t command, uint8_t feature, uint8_t log_address, uint8_t pages,
	uint8_t *out, IDEREGS *registers_after)
{
	if (!ata_request_allowed(command, feature, log_address, pages)) {
		HLOG_E("disk: ATA %02X/%02X (log %02X, %u pages) refused: not on the read-only list", command, feature,
			log_address, pages);
		return STATUS_INVALID_PARAMETER;
	}
	const bool read_log = command == ATA_SMART && feature == SMART_READ_LOG;
	IDE_PASS_THROUGH request = { 0 };
	request.registers.features = feature;
	request.registers.sector_count = read_log ? pages : 1;
	request.registers.sector_number = read_log ? log_address : 1;
	request.registers.drive_head = 0xA0;
	request.registers.command = command;
	if (command == ATA_SMART) {
		request.registers.cyl_low = 0x4F; // SMART's signature
		request.registers.cyl_high = 0xC2;
	}
	// RETURN STATUS has no data phase: run 1 failed it with 0xC000016B while it carried a 512-byte buffer.
	const bool has_data = !(command == ATA_SMART && feature == SMART_RETURN_STATUS);
	const uint32_t bytes = (uint32_t)(read_log ? pages : 1) * SECTOR_BYTES;
	request.data_bytes = has_data ? bytes : 0;
	request.data = has_data ? sector : NULL;
	memset(sector, 0, bytes);

	if (read_log)
		hlog_step("disk: [%s] ATA %02X/%02X log %02X, %u pages", disk->name, command, feature, log_address, pages);
	else
		hlog_step("disk: [%s] ATA %02X/%02X", disk->name, command, feature);
	uint32_t returned = 0;
	const NTSTATUS status =
		disk_ioctl(disk, IOCTL_IDE_PASS_THROUGH, &request, sizeof request, &request, sizeof request, &returned);
	// The registers as the call returns them: the command register then holds the drive's status and features its
	// error (docs/research.md run 9: 58h after a data command, 50h after RETURN STATUS, error 00h).
	HLOG_T("disk: [%s] IDE_PASS_THROUGH %02X/%02X: status 0x%08X, returned %u, ATA status %02X, error %02X",
		disk->name, command, feature, (unsigned)status, (unsigned)returned, request.registers.command,
		request.registers.features);
	if (registers_after)
		*registers_after = request.registers;
	if (out)
		memcpy(out, sector, bytes);
	return status;
}

static NTSTATUS ata_command(const DISK *disk, uint8_t command, uint8_t feature, uint8_t out[SECTOR_BYTES],
	IDEREGS *registers_after)
{
	return ata_send(disk, command, feature, 0, 1, out, registers_after);
}

// The SMART log directory, then the Device Statistics log's page 0 if the directory lists the log, then in one read
// the pages up to the highest of 1, 5 and 7 that page 0 lists (SMART READ LOG always starts at page 0).
static void read_device_statistics(const DISK *disk, DeviceStatistics *stats)
{
	static uint8_t pages[BUFFER_BYTES];
	if (!NT_SUCCESS(ata_send(disk, ATA_SMART, SMART_READ_LOG, LOG_DIRECTORY, 1, pages, NULL))) {
		snprintf(stats->note, sizeof stats->note, "SMART log directory not readable");
		HLOG_E("devstat: %s", stats->note);
		return;
	}
	hlog_hex(pages, SECTOR_BYTES);
	if (!devstat_read_directory(stats, pages))
		return;

	if (!NT_SUCCESS(ata_send(disk, ATA_SMART, SMART_READ_LOG, LOG_DEVICE_STATISTICS, 1, pages, NULL))) {
		snprintf(stats->note, sizeof stats->note, "Device Statistics page 0 not readable");
		HLOG_E("devstat: %s", stats->note);
		return;
	}
	HLOG_D("devstat: page 00:");
	hlog_hex(pages, SECTOR_BYTES);
	if (!devstat_read_page_list(stats, pages))
		return;

	const uint8_t count = devstat_pages_wanted(stats);
	if (count < 2)
		return;
	if (!NT_SUCCESS(ata_send(disk, ATA_SMART, SMART_READ_LOG, LOG_DEVICE_STATISTICS, count, pages, NULL))) {
		snprintf(stats->note, sizeof stats->note, "Device Statistics pages 0-%u not readable", count - 1u);
		HLOG_E("devstat: %s", stats->note);
		return;
	}
	for (uint8_t p = 1; hlog_dumps() && p < count; p++) {
		HLOG_D("devstat: page %02X:", p);
		hlog_hex(pages + p * SECTOR_BYTES, SECTOR_BYTES);
	}
	devstat_read_pages(stats, pages, count);
}

static void probe_geometry(const DISK *disk)
{
	uint32_t geometry[2] = { 0, 0 };
	uint32_t returned = 0;
	hlog_step("disk: [%s] GET_DRIVE_GEOMETRY", disk->name);
	const NTSTATUS status =
		disk_ioctl(disk, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, geometry, sizeof geometry, &returned);
	HLOG_T("disk: [%s] GET_DRIVE_GEOMETRY: status 0x%08X, %u sectors of %u bytes", disk->name,
		(unsigned)status, (unsigned)geometry[0], (unsigned)geometry[1]);
}

// IDENTIFY, then the SMART status, data and thresholds; true once IDENTIFY gave real data.
static bool read_ata(const DISK *disk, DiskInfo *info)
{
	static uint8_t identify[SECTOR_BYTES], data[SECTOR_BYTES], thresholds[SECTOR_BYTES];
	IDEREGS registers;

	NTSTATUS status = ata_command(disk, ATA_IDENTIFY, 0, identify, &registers);
	if (!NT_SUCCESS(status)) {
		snprintf(info->error, sizeof info->error, "IDENTIFY [%s] failed: 0x%08X", disk->name, (unsigned)status);
		return false;
	}
	hlog_hex_identify(identify);
	if (!ata_looks_like_identify(identify)) {
		snprintf(info->error, sizeof info->error, "IDENTIFY [%s]: data is not IDENTIFY", disk->name);
		return false;
	}
	info->identified = true;
	info->path = disk->name;
	ata_read_identify(info, identify);

	status = ata_command(disk, ATA_SMART, SMART_RETURN_STATUS, NULL, &registers);
	if (NT_SUCCESS(status)) {
		HLOG_I("smart: status registers after: cyl_low %02X, cyl_high %02X", registers.cyl_low,
			registers.cyl_high);
		info->smart_status = ata_smart_status(registers.cyl_low, registers.cyl_high);
	}

	info->have_smart = NT_SUCCESS(ata_command(disk, ATA_SMART, SMART_READ_DATA, data, NULL));
	if (info->have_smart)
		hlog_hex(data, SECTOR_BYTES);
	info->have_thresholds = NT_SUCCESS(ata_command(disk, ATA_SMART, SMART_READ_THRESHOLDS, thresholds, NULL));
	if (info->have_thresholds)
		hlog_hex(thresholds, SECTOR_BYTES);
	if (info->have_smart)
		ata_read_smart(info, data, info->have_thresholds ? thresholds : NULL);
	if (info->smart_enabled)
		read_device_statistics(disk, &info->devstat);
	disk_derive_health(info);
	return true;
}

// The security sector at byte 0x2000 holds the drive's serial, firmware and model as the factory's IDENTIFY gave
// them. Read only, as xsdk's probe_hdd_security reads it; logged for research.
static void log_security_sector(const DISK *disk)
{
	enum { OFFSET = 0x2000, FIRMWARE = 0x018, MODEL = 0x020, IRP_MJ_READ = 2 };
	uint64_t offset = OFFSET;
	hlog_step("disk: [%s] read security sector", disk->name);
	memset(sector, 0, 4096);
	const NTSTATUS status = IoSynchronousFsdRequest(IRP_MJ_READ, disk->object, sector, 4096, &offset);
	if (!NT_SUCCESS(status)) {
		HLOG_E("disk: security sector read failed 0x%08X", (unsigned)status);
		return;
	}
	if (memcmp(sector, "Josh", 4) != 0) {
		HLOG_E("disk: security sector has no Josh magic");
		return;
	}
	HLOG_I("disk: security sector: %.40s / fw %.8s", (const char *)sector + MODEL,
		(const char *)sector + FIRMWARE);
}

static NTSTATUS open_disk(const char *path, uint32_t access, HANDLE *handle)
{
	ANSI_STRING name;
	kx_ansi(&name, path);
	const OBJECT_ATTRIBUTES attributes = { 0, &name, OBJ_CASE_INSENSITIVE };
	IO_STATUS_BLOCK io_status = { 0 };
	return NtCreateFile(handle, access | SYNCHRONIZE, &attributes, &io_status, NULL, 0,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
}

static const char *const WHOLE_DISK = "\\Device\\Harddisk0\\Partition0";

// Way 1: a file handle and NtDeviceIoControlFile.
static bool try_handle(DiskInfo *info)
{
	HANDLE handle = 0;
	hlog_step("disk: open %s", WHOLE_DISK);
	// The pass-through IOCTL asks for read and write access; only read commands are ever sent.
	NTSTATUS status = open_disk(WHOLE_DISK, (uint32_t)GENERIC_READ | (uint32_t)GENERIC_WRITE, &handle);
	HLOG_T("disk: open %s (read+write): 0x%08X", WHOLE_DISK, (unsigned)status);
	if (!NT_SUCCESS(status)) {
		status = open_disk(WHOLE_DISK, (uint32_t)GENERIC_READ, &handle);
		HLOG_T("disk: open %s (read): 0x%08X", WHOLE_DISK, (unsigned)status);
	}
	if (!NT_SUCCESS(status)) {
		snprintf(info->error, sizeof info->error, "No hard drive found (open: 0x%08X)", (unsigned)status);
		return false;
	}
	const DISK disk = { handle, 0, "handle" };
	probe_geometry(&disk);
	const bool ok = read_ata(&disk, info);
	NtClose(handle);
	return ok;
}

// Way 2: the device object, IoSynchronousDeviceIoControlRequest.
static bool try_object(DiskInfo *info)
{
	ANSI_STRING name;
	kx_ansi(&name, WHOLE_DISK);
	uint32_t object = 0;
	hlog_step("disk: reference %s", WHOLE_DISK);
	const NTSTATUS status = ObReferenceObjectByName(&name, 0, IoDeviceObjectType, NULL, &object);
	if (!NT_SUCCESS(status) || !object) {
		HLOG_E("disk: object reference failed 0x%08X", (unsigned)status);
		return false;
	}
	const DISK disk = { 0, object, "object" };
	probe_geometry(&disk);
	log_security_sector(&disk);
	const bool ok = read_ata(&disk, info);
	ObDereferenceObject(object);
	return ok;
}

void disk_read(DiskInfo *info)
{
	memset(info, 0, sizeof *info);
	sector = MmAllocatePhysicalMemoryEx(0, 4096, PAGE_READWRITE, 0, UINT32_MAX, 4096);
	if (!sector) {
		snprintf(info->error, sizeof info->error, "Out of physical memory");
		disk_grade(info);
		return;
	}
	bool ok = false;
	if (kx.nt_device_io_control_file)
		ok = try_handle(info);
	else
		snprintf(info->error, sizeof info->error, "NtDeviceIoControlFile not found");
	if (!ok) {
		// Keep the first way's error: it says more than the fallback's.
		char first_error[sizeof info->error];
		memcpy(first_error, info->error, sizeof first_error);
		ok = try_object(info);
		if (ok)
			info->error[0] = 0;
		else
			memcpy(info->error, first_error, sizeof first_error);
	}
	MmFreePhysicalMemory(0, sector);
	sector = NULL;
	disk_grade(info);
	HLOG_I("disk: health %s (%s)%s%s", grade_name(info->grade), info->grade_reason, info->error[0] ? "; " : "",
		info->error);
}
