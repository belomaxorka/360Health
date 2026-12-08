// Looks for a way to send read-only ATA commands to the internal hard drive.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "kx.h"
#include "report.h"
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
		report("ATA %02X/%02X refused: not on the read-only list", command, feature);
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
}

static bool looks_like_identify(const uint8_t *data)
{
	char model[41];
	ata_string(data, 27, 20, model);
	if (!model[0])
		return false;
	for (const char *c = model; *c; c++)
		if (*c < 0x20 || *c > 0x7E)
			return false;
	return true;
}

static void report_identify(const uint8_t *data)
{
	char model[41], serial[21], firmware[9];
	ata_string(data, 27, 20, model);
	ata_string(data, 10, 10, serial);
	ata_string(data, 23, 4, firmware);
	const uint64_t lba48 = (uint64_t)word(data, 100) | (uint64_t)word(data, 101) << 16 |
		(uint64_t)word(data, 102) << 32 | (uint64_t)word(data, 103) << 48;
	const uint64_t lba28 = (uint64_t)word(data, 60) | (uint64_t)word(data, 61) << 16;
	const uint64_t sectors = lba48 ? lba48 : lba28;
	report("HDD: %s, fw %s", model, firmware);
	report("HDD serial: %s, %llu sectors (%.1f GB)", serial, (unsigned long long)sectors,
		(double)sectors * 512.0 / 1e9);
	report("SMART supported: %s, enabled: %s", word(data, 82) & 1 ? "yes" : "no", word(data, 85) & 1 ? "yes" : "no");
}

static const char *smart_name(uint8_t id)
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
	case 0xC3: return "Hardware ECC Recovered";
	case 0xC8: return "Write Error Rate";
	case 0xDF: return "Load/Unload Retry Count";
	case 0xE1: return "Load/Unload Cycle Count";
	case 0xBB: return "Reported Uncorrectable";
	case 0xBC: return "Command Timeout";
	case 0xBD: return "High Fly Writes";
	case 0xBE: return "Airflow Temperature";
	case 0xBF: return "G-Sense Error Rate";
	case 0xC0: return "Power-off Retract Count";
	case 0xC1: return "Load/Unload Cycles";
	case 0xC2: return "Temperature";
	case 0xC4: return "Reallocation Events";
	case 0xC5: return "Pending Sectors";
	case 0xC6: return "Offline Uncorrectable";
	case 0xC7: return "UDMA CRC Errors";
	default: return "";
	}
}

// Health the way CrystalDiskInfo judges it: Bad if a value is at or below a non-zero threshold, Caution if a sector
// counter is above zero, else Good.
static void report_health(const uint8_t *data, const uint8_t *thresholds)
{
	bool bad = false;
	bool caution = false;
	for (int i = 0; i < 30; i++) {
		const uint8_t *attribute = data + 2 + i * 12;
		if (!attribute[0])
			continue;
		unsigned threshold = 0;
		for (int j = 0; thresholds && j < 30; j++)
			if (thresholds[2 + j * 12] == attribute[0])
				threshold = thresholds[2 + j * 12 + 1];
		if (threshold && attribute[3] <= threshold)
			bad = true;
		const uint32_t raw32 =
			attribute[5] | (uint32_t)attribute[6] << 8 | (uint32_t)attribute[7] << 16 | (uint32_t)attribute[8] << 24;
		if ((attribute[0] == 0x05 || attribute[0] == 0xC5 || attribute[0] == 0xC6) && raw32)
			caution = true;
	}
	report("Health (by thresholds): %s", bad ? "BAD" : caution ? "CAUTION" : "GOOD");
}

static void report_smart(const uint8_t *data, const uint8_t *thresholds)
{
	report_health(data, thresholds);
	xsdk_log_write("smart: ID  name                        cur wst thr  raw");
	for (int i = 0; i < 30; i++) {
		const uint8_t *attribute = data + 2 + i * 12;
		if (!attribute[0])
			continue;
		unsigned threshold = 0;
		for (int j = 0; thresholds && j < 30; j++)
			if (thresholds[2 + j * 12] == attribute[0])
				threshold = thresholds[2 + j * 12 + 1];
		uint64_t raw = 0;
		for (int b = 5; b >= 0; b--)
			raw = raw << 8 | attribute[5 + b];
		xsdk_log_write("smart: %02X  %-27s %3u %3u %3u  %llu", attribute[0], smart_name(attribute[0]), attribute[3],
			attribute[4], threshold, (unsigned long long)raw);
		// The attributes that matter most go on screen too.
		switch (attribute[0]) {
		case 0xBE:
		case 0xC2:
			// Raw packs the current, lowest and highest temperature into bytes 0, 2 and 4.
			report("  %s: %u C (min %u, max %u)", smart_name(attribute[0]), attribute[5], attribute[7],
				attribute[9]);
			break;
		case 0x05: case 0x09: case 0x0C: case 0xC5: case 0xC6: case 0xC7:
			report("  %s: %llu (value %u, threshold %u)", smart_name(attribute[0]), (unsigned long long)raw,
				attribute[3], threshold);
			break;
		default:
			break;
		}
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
static bool probe_ata(const DISK *disk)
{
	static uint8_t identify[SECTOR_BYTES], data[SECTOR_BYTES], thresholds[SECTOR_BYTES];
	IDEREGS registers;

	NTSTATUS status = ata_command(disk, ATA_IDENTIFY, 0, identify, &registers);
	if (!NT_SUCCESS(status)) {
		report("IDENTIFY [%s]: 0x%08X", disk->name, (unsigned)status);
		return false;
	}
	report_hex(identify, SECTOR_BYTES);
	if (!looks_like_identify(identify)) {
		report("IDENTIFY [%s]: call succeeded, data is not IDENTIFY", disk->name);
		return false;
	}
	report("IDENTIFY [%s]: OK", disk->name);
	report_identify(identify);

	status = ata_command(disk, ATA_SMART, SMART_RETURN_STATUS, NULL, &registers);
	if (NT_SUCCESS(status)) {
		xsdk_log_write("smart: status registers after: cyl_low %02X, cyl_high %02X", registers.cyl_low,
			registers.cyl_high);
		if (registers.cyl_low == 0x4F && registers.cyl_high == 0xC2)
			report("SMART health: PASSED");
		else if (registers.cyl_low == 0xF4 && registers.cyl_high == 0x2C)
			report("SMART health: FAILING (a threshold is exceeded)");
		else
			report("SMART health: unknown (registers not returned)");
	} else {
		report("SMART RETURN STATUS: 0x%08X", (unsigned)status);
	}

	const bool have_data = NT_SUCCESS(ata_command(disk, ATA_SMART, SMART_READ_DATA, data, NULL));
	if (have_data)
		report_hex(data, SECTOR_BYTES);
	const bool have_thresholds = NT_SUCCESS(ata_command(disk, ATA_SMART, SMART_READ_THRESHOLDS, thresholds, NULL));
	if (have_thresholds)
		report_hex(thresholds, SECTOR_BYTES);
	if (have_data)
		report_smart(data, have_thresholds ? thresholds : NULL);
	else
		report("SMART READ DATA failed");
	return true;
}

// The security sector at byte 0x2000 holds the drive's serial, firmware and model as the factory's IDENTIFY gave
// them: a fallback source for the drive's name. Read only, as xsdk's probe_hdd_security reads it.
static void probe_security_sector(const DISK *disk)
{
	enum { OFFSET = 0x2000, SERIAL = 0x004, FIRMWARE = 0x018, MODEL = 0x020, IRP_MJ_READ = 2 };
	uint64_t offset = OFFSET;
	memset(sector, 0, 4096);
	const NTSTATUS status = IoSynchronousFsdRequest(IRP_MJ_READ, disk->object, sector, 4096, &offset);
	if (!NT_SUCCESS(status)) {
		report("Security sector: read failed 0x%08X", (unsigned)status);
		return;
	}
	if (memcmp(sector, "Josh", 4) != 0) {
		report("Security sector: no Josh magic");
		return;
	}
	char serial[21], firmware[9], model[41];
	memcpy(serial, sector + SERIAL, 20);
	serial[20] = 0;
	memcpy(firmware, sector + FIRMWARE, 8);
	firmware[8] = 0;
	memcpy(model, sector + MODEL, 40);
	model[40] = 0;
	report("Security sector: %.40s / fw %.8s / sn %.20s", model, firmware, serial);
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
static bool try_handle(void)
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
		report("Disk handle: open failed 0x%08X", (unsigned)status);
		return false;
	}
	const DISK disk = { handle, 0, "handle" };
	probe_geometry(&disk);
	const bool ok = probe_ata(&disk);
	NtClose(handle);
	return ok;
}

// Way 2: the device object, IoSynchronousDeviceIoControlRequest; also reads the security sector.
static bool try_object(void)
{
	ANSI_STRING name;
	kx_ansi(&name, WHOLE_DISK);
	uint32_t object = 0;
	const NTSTATUS status = ObReferenceObjectByName(&name, 0, IoDeviceObjectType, NULL, &object);
	if (!NT_SUCCESS(status) || !object) {
		report("Disk object: reference failed 0x%08X", (unsigned)status);
		return false;
	}
	const DISK disk = { 0, object, "object" };
	probe_geometry(&disk);
	probe_security_sector(&disk);
	const bool ok = probe_ata(&disk);
	ObDereferenceObject(object);
	return ok;
}

void probe_disk(void)
{
	sector = MmAllocatePhysicalMemoryEx(0, 4096, PAGE_READWRITE, 0, UINT32_MAX, 4096);
	if (!sector) {
		report("Disk: MmAllocatePhysicalMemoryEx failed");
		return;
	}
	bool ok = false;
	if (kx.nt_device_io_control_file)
		ok = try_handle();
	else
		report("Disk: NtDeviceIoControlFile not found");
	if (!ok)
		ok = try_object();
	if (!ok)
		report("Disk: no ATA path found yet - send probe.log");
	MmFreePhysicalMemory(0, sector);
	sector = NULL;
}
