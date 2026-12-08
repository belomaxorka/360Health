// Reads the internal hard drive's identity and SMART data with read-only ATA commands.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "health.h"
#include "kx.h"
#include "xsdk/log.h"

enum {
	ATA_IDENTIFY = 0xEC,
	ATA_SMART = 0xB0,
	SMART_READ_DATA = 0xD0,
	SMART_READ_THRESHOLDS = 0xD1,
	SMART_RETURN_STATUS = 0xDA,
	SECTOR_BYTES = 512,
	// The original Xbox's CTL_CODE(IOCTL_SCSI_BASE, 0x040A, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS).
	IOCTL_IDE_PASS_THROUGH = 0x0004D028,
	IOCTL_DISK_GET_DRIVE_GEOMETRY = 0x00070000,
};

// The only commands this program ever sends to the drive.
static bool ata_allowed(uint8_t command, uint8_t feature)
{
	if (command == ATA_IDENTIFY)
		return true;
	return command == ATA_SMART &&
		(feature == SMART_READ_DATA || feature == SMART_READ_THRESHOLDS || feature == SMART_RETURN_STATUS);
}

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

static NTSTATUS ata_command(const DISK *disk, uint8_t command, uint8_t feature, uint8_t out[SECTOR_BYTES],
	IDEREGS *registers_after)
{
	if (!ata_allowed(command, feature)) {
		xsdk_log_write("disk: ATA %02X/%02X refused: not on the read-only list", command, feature);
		return STATUS_INVALID_PARAMETER;
	}
	IDE_PASS_THROUGH request = { 0 };
	request.registers.features = feature;
	request.registers.sector_count = 1;
	request.registers.sector_number = 1;
	request.registers.drive_head = 0xA0;
	request.registers.command = command;
	if (command == ATA_SMART) {
		request.registers.cyl_low = 0x4F; // SMART's signature
		request.registers.cyl_high = 0xC2;
	}
	// RETURN STATUS has no data phase: run 1 failed it with 0xC000016B while it carried a 512-byte buffer.
	const bool has_data = !(command == ATA_SMART && feature == SMART_RETURN_STATUS);
	request.data_bytes = has_data ? SECTOR_BYTES : 0;
	request.data = has_data ? sector : NULL;
	memset(sector, 0, SECTOR_BYTES);

	uint32_t returned = 0;
	const NTSTATUS status =
		disk_ioctl(disk, IOCTL_IDE_PASS_THROUGH, &request, sizeof request, &request, sizeof request, &returned);
	xsdk_log_write("disk: [%s] IDE_PASS_THROUGH %02X/%02X: status 0x%08X, returned %u", disk->name, command, feature,
		(unsigned)status, (unsigned)returned);
	if (registers_after)
		*registers_after = request.registers;
	if (out)
		memcpy(out, sector, SECTOR_BYTES);
	return status;
}

// ATA data is little-endian 16-bit words; the CPU is big-endian, so read bytes.
static uint16_t word(const uint8_t *data, int index)
{
	return (uint16_t)(data[index * 2] | data[index * 2 + 1] << 8);
}

// ATA strings swap the two bytes of each word.
static void ata_string(const uint8_t *data, int first_word, int words, char *out)
{
	int n = 0;
	for (int w = 0; w < words; w++) {
		out[n++] = (char)data[(first_word + w) * 2 + 1];
		out[n++] = (char)data[(first_word + w) * 2];
	}
	out[n] = 0;
	while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == 0))
		out[--n] = 0;
	const char *start = out;
	while (*start == ' ')
		start++;
	memmove(out, start, strlen(start) + 1);
	// Anything unprintable would draw as a box on screen and garble the report.
	for (char *c = out; *c; c++)
		if (*c < 0x20 || *c > 0x7E)
			*c = '?';
}

static bool looks_like_identify(const uint8_t *data)
{
	char model[41];
	ata_string(data, 27, 20, model);
	if (!model[0])
		return false;
	for (const char *c = model; *c; c++)
		if (*c == '?')
			return false;
	return true;
}

static void read_identify(DiskInfo *info, const uint8_t *data)
{
	ata_string(data, 27, 20, info->model);
	ata_string(data, 10, 10, info->serial);
	ata_string(data, 23, 4, info->firmware);
	const uint64_t lba48 = (uint64_t)word(data, 100) | (uint64_t)word(data, 101) << 16 |
		(uint64_t)word(data, 102) << 32 | (uint64_t)word(data, 103) << 48;
	const uint64_t lba28 = (uint64_t)word(data, 60) | (uint64_t)word(data, 61) << 16;
	info->sectors = lba48 ? lba48 : lba28;
	info->smart_supported = word(data, 82) & 1;
	info->smart_enabled = word(data, 85) & 1;
	xsdk_log_write("disk: %s, fw %s, %llu sectors, SMART supported %d, enabled %d", info->model, info->firmware,
		(unsigned long long)info->sectors, info->smart_supported, info->smart_enabled);
}

const char *smart_name(uint8_t id)
{
	switch (id) {
	case 0x01: return "Raw Read Error Rate";
	case 0x02: return "Throughput Performance";
	case 0x03: return "Spin-Up Time";
	case 0x04: return "Start/Stop Count";
	case 0x05: return "Reallocated Sectors";
	case 0x07: return "Seek Error Rate";
	case 0x08: return "Seek Time Performance";
	case 0x09: return "Power-On Hours";
	case 0x0A: return "Spin Retry Count";
	case 0x0B: return "Calibration Retry Count";
	case 0x0C: return "Power Cycle Count";
	// SSD attributes, as smartmontools names Samsung's.
	case 0xB1: return "Wear Leveling Count";
	case 0xB3: return "Used Reserved Blocks";
	case 0xB5: return "Program Fail Count";
	case 0xB6: return "Erase Fail Count";
	case 0xB7: return "Runtime Bad Blocks";
	case 0xBB: return "Reported Uncorrectable";
	case 0xBC: return "Command Timeout";
	case 0xBD: return "High Fly Writes";
	case 0xBE: return "Airflow Temperature";
	case 0xBF: return "G-Sense Error Rate";
	case 0xC0: return "Power-off Retract Count";
	case 0xC1: return "Load/Unload Cycles";
	case 0xC2: return "Temperature";
	case 0xC3: return "Hardware ECC Recovered";
	case 0xC4: return "Reallocation Events";
	case 0xC5: return "Pending Sectors";
	case 0xC6: return "Offline Uncorrectable";
	case 0xC7: return "UDMA CRC Errors";
	case 0xC8: return "Write Error Rate";
	case 0xDF: return "Load/Unload Retry Count";
	case 0xE1: return "Load/Unload Cycle Count";
	case 0xEB: return "POR Recovery Count";
	case 0xF1: return "Total LBAs Written";
	default: return "Vendor specific";
	}
}

const char *smart_status_name(SmartStatus status)
{
	switch (status) {
	case SMART_STATUS_PASSED: return "PASSED";
	case SMART_STATUS_FAILING: return "FAILING";
	default: return "unknown";
	}
}

// Temperature attributes pack the current, lowest and highest value into raw bytes 0, 2 and 4.
static bool is_packed_temperature(const SmartAttribute *attribute)
{
	return (attribute->id == 0xC2 || attribute->id == 0xBE) && attribute->raw_bytes[0] &&
		attribute->raw_bytes[0] < 100;
}

void smart_raw_text(const SmartAttribute *attribute, char *out, size_t out_bytes)
{
	const uint8_t *b = attribute->raw_bytes;
	if (is_packed_temperature(attribute) && b[2] && b[2] <= b[0] && b[0] <= b[4])
		snprintf(out, out_bytes, "%u C (%u-%u)", b[0], b[2], b[4]);
	else if (is_packed_temperature(attribute))
		snprintf(out, out_bytes, "%u C", b[0]);
	else
		snprintf(out, out_bytes, "%llu", (unsigned long long)attribute->raw);
}

const SmartAttribute *smart_find(const DiskInfo *disk, uint8_t id)
{
	for (int i = 0; i < disk->attribute_count; i++)
		if (disk->attributes[i].id == id)
			return &disk->attributes[i];
	return NULL;
}

// Sector counters CrystalDiskInfo calls Caution once their raw value is above zero.
static bool is_sector_counter(uint8_t id)
{
	return id == 0x05 || id == 0xC5 || id == 0xC6;
}

static void read_smart(DiskInfo *info, const uint8_t *data, const uint8_t *thresholds)
{
	xsdk_log_write("smart: ID  name                        cur wst thr  raw");
	for (int i = 0; i < SMART_MAX_ATTRIBUTES; i++) {
		const uint8_t *entry = data + 2 + i * 12;
		if (!entry[0])
			continue;
		SmartAttribute *attribute = &info->attributes[info->attribute_count++];
		attribute->id = entry[0];
		attribute->value = entry[3];
		attribute->worst = entry[4];
		memcpy(attribute->raw_bytes, entry + 5, 6);
		attribute->raw = 0;
		for (int b = 5; b >= 0; b--)
			attribute->raw = attribute->raw << 8 | entry[5 + b];
		attribute->threshold = 0;
		for (int j = 0; thresholds && j < SMART_MAX_ATTRIBUTES; j++)
			if (thresholds[2 + j * 12] == entry[0])
				attribute->threshold = thresholds[2 + j * 12 + 1];
		// Only the low 32 bits count for sector counters: some drives keep other numbers in the high bytes.
		const uint32_t raw32 = (uint32_t)attribute->raw;
		attribute->grade = GRADE_GOOD;
		if (attribute->threshold && attribute->value <= attribute->threshold)
			attribute->grade = GRADE_BAD;
		else if (is_sector_counter(attribute->id) && raw32)
			attribute->grade = GRADE_CAUTION;
		xsdk_log_write("smart: %02X  %-27s %3u %3u %3u  %llu", attribute->id, smart_name(attribute->id),
			attribute->value, attribute->worst, attribute->threshold, (unsigned long long)attribute->raw);
		// Raw packs the current, lowest and highest temperature into bytes 0, 2 and 4.
		if ((attribute->id == 0xC2 || (attribute->id == 0xBE && !info->have_temperature)) && entry[5] &&
			entry[5] < 100) {
			info->have_temperature = true;
			info->temperature = entry[5];
			// A range only if it holds the current value: Samsung SSDs leave those bytes zero.
			info->have_temperature_range = entry[7] && entry[7] <= entry[5] && entry[5] <= entry[9];
			info->temperature_min = entry[7];
			info->temperature_max = entry[9];
		}
	}
}

// Health the way CrystalDiskInfo judges it: Bad if a value is at or below a non-zero threshold or the drive says a
// threshold is exceeded, Caution if a sector counter is above zero, else Good.
static void grade_disk(DiskInfo *info)
{
	if (!info->identified) {
		info->grade = GRADE_UNKNOWN;
		snprintf(info->grade_reason, sizeof info->grade_reason, "Drive not reached");
		return;
	}
	if (!info->have_smart) {
		info->grade = info->smart_status == SMART_STATUS_FAILING ? GRADE_BAD : GRADE_UNKNOWN;
		snprintf(info->grade_reason, sizeof info->grade_reason, "SMART data not available");
		return;
	}
	info->grade = GRADE_GOOD;
	snprintf(info->grade_reason, sizeof info->grade_reason, "All attributes within limits");
	for (int i = 0; i < info->attribute_count; i++) {
		const SmartAttribute *attribute = &info->attributes[i];
		if (attribute->grade <= info->grade)
			continue;
		info->grade = attribute->grade;
		if (attribute->grade == GRADE_BAD)
			snprintf(info->grade_reason, sizeof info->grade_reason, "%s at threshold (%u <= %u)",
				smart_name(attribute->id), attribute->value, attribute->threshold);
		else
			snprintf(info->grade_reason, sizeof info->grade_reason, "%s: %lu", smart_name(attribute->id),
				(unsigned long)(uint32_t)attribute->raw);
	}
	if (info->smart_status == SMART_STATUS_FAILING) {
		info->grade = GRADE_BAD;
		snprintf(info->grade_reason, sizeof info->grade_reason, "Drive reports a SMART threshold exceeded");
	}
}

static void probe_geometry(const DISK *disk)
{
	uint32_t geometry[2] = { 0, 0 };
	uint32_t returned = 0;
	const NTSTATUS status =
		disk_ioctl(disk, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, geometry, sizeof geometry, &returned);
	xsdk_log_write("disk: [%s] GET_DRIVE_GEOMETRY: status 0x%08X, %u sectors of %u bytes", disk->name,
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
	kx_log_hex(identify, SECTOR_BYTES);
	if (!looks_like_identify(identify)) {
		snprintf(info->error, sizeof info->error, "IDENTIFY [%s]: data is not IDENTIFY", disk->name);
		return false;
	}
	info->identified = true;
	info->path = disk->name;
	read_identify(info, identify);

	status = ata_command(disk, ATA_SMART, SMART_RETURN_STATUS, NULL, &registers);
	if (NT_SUCCESS(status)) {
		xsdk_log_write("smart: status registers after: cyl_low %02X, cyl_high %02X", registers.cyl_low,
			registers.cyl_high);
		if (registers.cyl_low == 0x4F && registers.cyl_high == 0xC2)
			info->smart_status = SMART_STATUS_PASSED;
		else if (registers.cyl_low == 0xF4 && registers.cyl_high == 0x2C)
			info->smart_status = SMART_STATUS_FAILING;
	}

	info->have_smart = NT_SUCCESS(ata_command(disk, ATA_SMART, SMART_READ_DATA, data, NULL));
	if (info->have_smart)
		kx_log_hex(data, SECTOR_BYTES);
	info->have_thresholds = NT_SUCCESS(ata_command(disk, ATA_SMART, SMART_READ_THRESHOLDS, thresholds, NULL));
	if (info->have_thresholds)
		kx_log_hex(thresholds, SECTOR_BYTES);
	if (info->have_smart)
		read_smart(info, data, info->have_thresholds ? thresholds : NULL);
	return true;
}

// The security sector at byte 0x2000 holds the drive's serial, firmware and model as the factory's IDENTIFY gave
// them. Read only, as xsdk's probe_hdd_security reads it; logged for research.
static void log_security_sector(const DISK *disk)
{
	enum { OFFSET = 0x2000, FIRMWARE = 0x018, MODEL = 0x020, IRP_MJ_READ = 2 };
	uint64_t offset = OFFSET;
	memset(sector, 0, 4096);
	const NTSTATUS status = IoSynchronousFsdRequest(IRP_MJ_READ, disk->object, sector, 4096, &offset);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("disk: security sector read failed 0x%08X", (unsigned)status);
		return;
	}
	if (memcmp(sector, "Josh", 4) != 0) {
		xsdk_log_write("disk: security sector has no Josh magic");
		return;
	}
	xsdk_log_write("disk: security sector: %.40s / fw %.8s", (const char *)sector + MODEL,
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
	// The pass-through IOCTL asks for read and write access; only read commands are ever sent.
	NTSTATUS status = open_disk(WHOLE_DISK, (uint32_t)GENERIC_READ | (uint32_t)GENERIC_WRITE, &handle);
	xsdk_log_write("disk: open %s (read+write): 0x%08X", WHOLE_DISK, (unsigned)status);
	if (!NT_SUCCESS(status)) {
		status = open_disk(WHOLE_DISK, (uint32_t)GENERIC_READ, &handle);
		xsdk_log_write("disk: open %s (read): 0x%08X", WHOLE_DISK, (unsigned)status);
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
	const NTSTATUS status = ObReferenceObjectByName(&name, 0, IoDeviceObjectType, NULL, &object);
	if (!NT_SUCCESS(status) || !object) {
		xsdk_log_write("disk: object reference failed 0x%08X", (unsigned)status);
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
		grade_disk(info);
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
	grade_disk(info);
	xsdk_log_write("disk: health %s (%s)%s%s", grade_name(info->grade), info->grade_reason, info->error[0] ? "; " : "",
		info->error);
}
