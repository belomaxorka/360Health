// Reads the DVD drive's model and firmware with one read-only command, ATA IDENTIFY PACKET DEVICE, sent through
// IOCTL_IDE_PASS_THROUGH on \Device\CdRom0 as disk.c sends IDENTIFY to the hard drive. This file does the I/O;
// dvd_parse.c checks the command against the read-only list and parses the answer.
//
// Why not SCSI INQUIRY: the 17559 kernel's CdRom driver takes IOCTL_SCSI_PASS_THROUGH_DIRECT only in the original
// Xbox's 36-byte layout and then refuses INQUIRY from a title with sense 5/55/00, on a Corona and a Xenon alike;
// IOCTL_IDE_PASS_THROUGH goes to its generic IDE routine instead (console runs 10-19).
//
// The request runs on a worker thread: if the drive never answers, the app waits DVD_WAIT_MS, says so, and goes on
// without it. The worker is then left as it is, with its memory, never freed under it.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ata_parse.h"
#include "dvd_parse.h"
#include "health.h"
#include "hlog.h"
#include "kx.h"
#include "xsdk/thread.h"

enum {
	// The original Xbox's CTL_CODE(IOCTL_SCSI_BASE, 0x040A, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS).
	IOCTL_IDE_PASS_THROUGH = 0x0004D028,
	DVD_WAIT_MS = 12000,
	POLL_MS = 20,
	DATA_BYTES = 4096,
};

typedef struct {
	uint8_t features, sector_count, sector_number, cyl_low, cyl_high, drive_head, command, host_sends_data;
} IDEREGS;

// The original Xbox's ATA_PASS_THROUGH, as disk.c sends it: 16 bytes with 32-bit pointers.
typedef struct {
	IDEREGS registers;
	uint32_t data_bytes;
	void *data;
} IDE_PASS_THROUGH;
_Static_assert(sizeof(IDE_PASS_THROUGH) == 16, "IDE_PASS_THROUGH is 16 bytes with 32-bit pointers");

typedef struct {
	HANDLE handle;
	uint32_t object;
	const char *name;
} DRIVE;

static uint8_t *data; // physically contiguous, for DMA
// Set by dvd_read when it stops waiting: from then on the worker touches nothing shared (the hang trail is closed
// at exit with no lock around it).
static volatile uint32_t worker_abandoned;

static NTSTATUS drive_ioctl(const DRIVE *drive, void *request, uint32_t request_bytes, uint32_t *returned)
{
	if (drive->object)
		return IoSynchronousDeviceIoControlRequest(IOCTL_IDE_PASS_THROUGH, drive->object, request, request_bytes,
			request, request_bytes, returned);
	IO_STATUS_BLOCK io_status = { 0 };
	const NTSTATUS status = kx.nt_device_io_control_file(drive->handle, 0, NULL, NULL, &io_status,
		IOCTL_IDE_PASS_THROUGH, request, request_bytes, request, request_bytes);
	if (returned)
		*returned = io_status.information;
	return status;
}

// IDENTIFY PACKET DEVICE into data; true once it gave ATAPI data.
static bool read_drive(const DRIVE *drive, DvdInfo *info)
{
	if (!dvd_allowed(ATA_IDENTIFY_PACKET)) {
		snprintf(info->error, sizeof info->error, "ATA %02X refused: not on the read-only list", ATA_IDENTIFY_PACKET);
		HLOG_E("dvd: %s", info->error);
		return false;
	}
	IDE_PASS_THROUGH request = { 0 };
	memset(data, 0, DATA_BYTES);
	request.registers.sector_count = 1;
	request.registers.drive_head = 0xA0;
	request.registers.command = ATA_IDENTIFY_PACKET;
	request.data_bytes = SECTOR_BYTES;
	request.data = data;
	hlog_step("dvd: [%s] ATA %02X", drive->name, ATA_IDENTIFY_PACKET);
	uint32_t returned = 0;
	const NTSTATUS status = drive_ioctl(drive, &request, sizeof request, &returned);
	if (__atomic_load_n(&worker_abandoned, __ATOMIC_ACQUIRE))
		return false;
	// The registers as the call returns them: the command register holds the drive's status, features its error
	// (console run 19: 58h, 00h).
	HLOG_T("dvd: [%s] IDE_PASS_THROUGH %02X: status 0x%08X, returned %u, ATA status %02X, error %02X", drive->name,
		ATA_IDENTIFY_PACKET, (unsigned)status, (unsigned)returned, request.registers.command,
		request.registers.features);
	if (!NT_SUCCESS(status)) {
		snprintf(info->error, sizeof info->error, "IDENTIFY PACKET [%s] failed: 0x%08X", drive->name,
			(unsigned)status);
		HLOG_E("dvd: %s", info->error);
		return false;
	}
	// Blanks the serial (words 10-19) and the WWN, as for the hard drive.
	hlog_hex_identify(data);
	if (!dvd_read_identify_packet(info, data)) {
		snprintf(info->error, sizeof info->error, "IDENTIFY PACKET [%s]: not ATAPI data (ATA status %02X)",
			drive->name, request.registers.command);
		HLOG_E("dvd: %s", info->error);
		return false;
	}
	info->identified = true;
	info->path = drive->name;
	HLOG_I("dvd: [%s] device type %02X, model \"%s\", firmware \"%s\"", drive->name, info->device_type, info->model,
		info->firmware);
	return true;
}

static const char *const DRIVE_PATH = "\\Device\\CdRom0";

static NTSTATUS open_drive(uint32_t access, HANDLE *handle)
{
	ANSI_STRING name;
	kx_ansi(&name, DRIVE_PATH);
	const OBJECT_ATTRIBUTES attributes = { 0, &name, OBJ_CASE_INSENSITIVE };
	IO_STATUS_BLOCK io_status = { 0 };
	return NtCreateFile(handle, access | SYNCHRONIZE, &attributes, &io_status, NULL, 0,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
}

// Way 1: a file handle and NtDeviceIoControlFile. The device opens with no disc in (console run 10).
static bool try_handle(DvdInfo *info)
{
	HANDLE handle = 0;
	hlog_step("dvd: open %s", DRIVE_PATH);
	// The pass-through IOCTL asks for read and write access; only a read command is ever sent.
	NTSTATUS status = open_drive((uint32_t)GENERIC_READ | (uint32_t)GENERIC_WRITE, &handle);
	HLOG_T("dvd: open %s (read+write): 0x%08X", DRIVE_PATH, (unsigned)status);
	if (!NT_SUCCESS(status)) {
		status = open_drive((uint32_t)GENERIC_READ, &handle);
		HLOG_T("dvd: open %s (read): 0x%08X", DRIVE_PATH, (unsigned)status);
	}
	if (!NT_SUCCESS(status)) {
		snprintf(info->error, sizeof info->error, "No DVD drive found (open: 0x%08X)", (unsigned)status);
		HLOG_E("dvd: %s", info->error);
		return false;
	}
	const DRIVE drive = { handle, 0, "handle" };
	const bool ok = read_drive(&drive, info);
	NtClose(handle);
	return ok;
}

// Way 2: the device object, IoSynchronousDeviceIoControlRequest.
static bool try_object(DvdInfo *info)
{
	ANSI_STRING name;
	kx_ansi(&name, DRIVE_PATH);
	uint32_t object = 0;
	hlog_step("dvd: reference %s", DRIVE_PATH);
	const NTSTATUS status = ObReferenceObjectByName(&name, 0, IoDeviceObjectType, NULL, &object);
	if (!NT_SUCCESS(status) || !object) {
		HLOG_E("dvd: object reference failed 0x%08X", (unsigned)status);
		return false;
	}
	const DRIVE drive = { 0, object, "object" };
	const bool ok = read_drive(&drive, info);
	ObDereferenceObject(object);
	return ok;
}

// The worker's result, and whether it is done; written by the worker, read by dvd_read once done is set.
static DvdInfo worker_info;
static volatile uint32_t worker_done;

static uint32_t worker(void *context)
{
	(void)context;
	DvdInfo *const info = &worker_info;
	bool ok = false;
	if (kx.nt_device_io_control_file)
		ok = try_handle(info);
	else
		snprintf(info->error, sizeof info->error, "NtDeviceIoControlFile not found");
	if (!ok) {
		// Keep the first way's error: it says more than the fallback's.
		char first_error[sizeof info->error];
		memcpy(first_error, info->error, sizeof first_error);
		memset(info, 0, sizeof *info);
		if (__atomic_load_n(&worker_abandoned, __ATOMIC_ACQUIRE))
			return 0;
		ok = try_object(info);
		if (!ok)
			memcpy(info->error, first_error, sizeof first_error);
		else if (first_error[0])
			snprintf(info->error, sizeof info->error, "%.64s; the object way answered", first_error);
	}
	__atomic_store_n(&worker_done, 1, __ATOMIC_RELEASE);
	return 0;
}

void dvd_read(DvdInfo *info)
{
	memset(info, 0, sizeof *info);
	data = MmAllocatePhysicalMemoryEx(0, DATA_BYTES, PAGE_READWRITE, 0, UINT32_MAX, DATA_BYTES);
	if (!data) {
		snprintf(info->error, sizeof info->error, "Out of physical memory");
		return;
	}
	memset(&worker_info, 0, sizeof worker_info);
	worker_done = 0;
	worker_abandoned = 0;
	HANDLE thread = 0;
	hlog_step("dvd: start the worker");
	const NTSTATUS status = xsdk_thread_create(&thread, 0, worker, NULL);
	if (!NT_SUCCESS(status)) {
		snprintf(info->error, sizeof info->error, "Could not start the DVD thread: 0x%08X", (unsigned)status);
		HLOG_E("dvd: %s", info->error);
		MmFreePhysicalMemory(0, data);
		data = NULL;
		return;
	}
	NtClose(thread); // the thread runs on without its handle
	uint32_t waited = 0;
	while (!__atomic_load_n(&worker_done, __ATOMIC_ACQUIRE) && waited < DVD_WAIT_MS) {
		xsdk_thread_sleep(POLL_MS);
		waited += POLL_MS;
	}
	if (!__atomic_load_n(&worker_done, __ATOMIC_ACQUIRE)) {
		__atomic_store_n(&worker_abandoned, 1, __ATOMIC_RELEASE);
		// Left running with its buffer: freeing either under a request the drive may still finish is worse.
		snprintf(info->error, sizeof info->error, "The DVD drive did not answer in %u s", DVD_WAIT_MS / 1000u);
		HLOG_E("dvd: %s; going on without it", info->error);
		return;
	}
	*info = worker_info;
	MmFreePhysicalMemory(0, data);
	data = NULL;
	HLOG_I("dvd: %s in %u ms%s%s", info->identified ? "identified" : "not identified", (unsigned)waited,
		info->error[0] ? "; " : "", info->error);
}
