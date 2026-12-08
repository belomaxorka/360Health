// Parses and grades what the hard drive returns; no kernel calls (ata_parse.h). The I/O is disk.c's.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ata_parse.h"
#include "health.h"
#include "hlog.h"

bool ata_allowed(uint8_t command, uint8_t feature, uint8_t log_address)
{
	if (command == ATA_IDENTIFY)
		return true;
	if (command != ATA_SMART)
		return false;
	if (feature == SMART_READ_LOG)
		return log_address == LOG_DIRECTORY || log_address == LOG_DEVICE_STATISTICS;
	return feature == SMART_READ_DATA || feature == SMART_READ_THRESHOLDS || feature == SMART_RETURN_STATUS;
}

bool ata_request_allowed(uint8_t command, uint8_t feature, uint8_t log_address, uint8_t pages)
{
	return ata_allowed(command, feature, log_address) && pages >= 1 && pages <= MAX_LOG_PAGES;
}

// ATA data is little-endian 16-bit words; the CPU is big-endian, so read bytes.
uint16_t ata_word(const uint8_t *data, int index)
{
	return (uint16_t)(data[index * 2] | data[index * 2 + 1] << 8);
}

// ATA strings swap the two bytes of each word.
void ata_string(const uint8_t *data, int first_word, int words, char *out)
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

bool ata_looks_like_identify(const uint8_t *identify)
{
	char model[41];
	ata_string(identify, 27, 20, model);
	if (!model[0])
		return false;
	for (const char *c = model; *c; c++)
		if (*c == '?')
			return false;
	return true;
}

void ata_read_identify(DiskInfo *info, const uint8_t *identify)
{
	const uint8_t *data = identify;
	ata_string(data, 27, 20, info->model);
	ata_string(data, 10, 10, info->serial);
	ata_string(data, 23, 4, info->firmware);
	const uint64_t lba48 = (uint64_t)ata_word(data, 100) | (uint64_t)ata_word(data, 101) << 16 |
		(uint64_t)ata_word(data, 102) << 32 | (uint64_t)ata_word(data, 103) << 48;
	const uint64_t lba28 = (uint64_t)ata_word(data, 60) | (uint64_t)ata_word(data, 61) << 16;
	info->sectors = lba48 ? lba48 : lba28;
	info->smart_supported = ata_word(data, 82) & 1;
	info->smart_enabled = ata_word(data, 85) & 1;
	HLOG_I("disk: %s, fw %s, %llu sectors, SMART supported %d, enabled %d", info->model, info->firmware,
		(unsigned long long)info->sectors, info->smart_supported, info->smart_enabled);

	// ACS-3 7.12.7.79 / A.11.5.4: word 217, the nominal media rotation rate: 0001h non-rotating, 0401h-FFFEh rpm,
	// 0000h not reported, the rest reserved. 7.12.7.70: word 169 bit 0, TRIM supported.
	const uint16_t rotation = ata_word(data, 217);
	if (rotation == 1)
		info->type = DRIVE_TYPE_SSD;
	else if (rotation >= 0x0401 && rotation <= 0xFFFE) {
		info->type = DRIVE_TYPE_HDD;
		info->rpm = rotation;
	}
	info->trim = ata_word(data, 169) & 1;
	// Word 106 (valid if bits 15:14 are 01b): bit 12 set means words 117-118 give the words per logical sector.
	const uint16_t sector_info = ata_word(data, 106);
	const uint32_t sector_words = (uint32_t)ata_word(data, 117) | (uint32_t)ata_word(data, 118) << 16;
	info->logical_sector_bytes =
		(sector_info & 0xC000) == 0x4000 && sector_info & 0x1000 && sector_words ? sector_words * 2 : SECTOR_BYTES;
	HLOG_I("disk: word 217 = 0x%04X (%s), TRIM %d, %u-byte logical sectors", rotation,
		info->type == DRIVE_TYPE_SSD ? "SSD" : info->type == DRIVE_TYPE_HDD ? "rpm" : "unknown", info->trim,
		(unsigned)info->logical_sector_bytes);
}

SmartStatus ata_smart_status(uint8_t cyl_low, uint8_t cyl_high)
{
	if (cyl_low == 0x4F && cyl_high == 0xC2)
		return SMART_STATUS_PASSED;
	if (cyl_low == 0xF4 && cyl_high == 0x2C)
		return SMART_STATUS_FAILING;
	return SMART_STATUS_UNKNOWN;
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

void ata_read_smart(DiskInfo *info, const uint8_t *data, const uint8_t *thresholds)
{
	HLOG_I("smart: ID  name                        cur wst thr  raw");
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
		HLOG_I("smart: %02X  %-27s %3u %3u %3u  %llu", attribute->id, smart_name(attribute->id),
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

// ---- Device Statistics (ACS-3 r5 annex A.5) ----

static uint64_t qword(const uint8_t *data)
{
	uint64_t value = 0;
	for (int b = 7; b >= 0; b--)
		value = value << 8 | data[b];
	return value;
}

// A statistic's value (bits 55:0) if its flags say supported (bit 63) and valid (bit 62): ACS-3 tables A.7, A.8.
static bool statistic(const uint8_t *page, int offset, uint64_t *value)
{
	const uint64_t q = qword(page + offset);
	if ((q >> 62) != 3)
		return false;
	*value = q & 0x00FFFFFFFFFFFFFFull;
	return true;
}

// Every page starts with a header qword: REVISION NUMBER in bits 15:0 (0 = page not supported), LOG PAGE NUMBER in
// bits 23:16.
static bool page_header_ok(const uint8_t *page, uint8_t number)
{
	const uint16_t revision = (uint16_t)(page[0] | page[1] << 8);
	if (revision && page[2] == number)
		return true;
	HLOG_I("devstat: page %02X header: revision %04X, page %02X: not used", number, revision, page[2]);
	return false;
}

static bool page_listed(const DeviceStatistics *stats, uint8_t number)
{
	for (int i = 0; i < stats->page_count; i++)
		if (stats->pages[i] == number)
			return true;
	return false;
}

// Plausible degrees: a signed byte (table A.15); anything far outside a drive's range is not a reading.
static bool temperature_value(const uint8_t *page, int offset, int8_t *out)
{
	uint64_t value;
	if (!statistic(page, offset, &value))
		return false;
	const int8_t celsius = (int8_t)(uint8_t)value;
	if (celsius < -40 || celsius > 125)
		return false;
	*out = celsius;
	return true;
}

static void read_general_page(DeviceStatistics *stats, const uint8_t *page)
{
	// Table A.11: Power-on Hours at 16 (bits 31:0), Logical Sectors Written at 24 and Read at 40 (bits 47:0).
	uint64_t value;
	if (!page_header_ok(page, 0x01))
		return;
	if ((stats->have_hours = statistic(page, 16, &value)))
		stats->power_on_hours = (uint32_t)value;
	if ((stats->have_written = statistic(page, 24, &value)))
		stats->sectors_written = value & 0xFFFFFFFFFFFFull;
	if ((stats->have_read = statistic(page, 40, &value)))
		stats->sectors_read = value & 0xFFFFFFFFFFFFull;
	HLOG_I("devstat: general: power-on hours %s%lu, sectors written %s%llu, read %s%llu",
		stats->have_hours ? "" : "(none) ", (unsigned long)stats->power_on_hours, stats->have_written ? "" : "(none) ",
		(unsigned long long)stats->sectors_written, stats->have_read ? "" : "(none) ",
		(unsigned long long)stats->sectors_read);
}

static void read_temperature_page(DeviceStatistics *stats, const uint8_t *page)
{
	// Table A.15: Current Temperature at 8, Highest at 32, Lowest at 40, each a signed byte in bits 7:0.
	if (!page_header_ok(page, 0x05))
		return;
	stats->have_temperature = temperature_value(page, 8, &stats->temperature);
	stats->have_highest = temperature_value(page, 32, &stats->highest);
	stats->have_lowest = temperature_value(page, 40, &stats->lowest);
	HLOG_I("devstat: temperature: current %s%d, highest %s%d, lowest %s%d",
		stats->have_temperature ? "" : "(none) ", stats->temperature, stats->have_highest ? "" : "(none) ",
		stats->highest, stats->have_lowest ? "" : "(none) ", stats->lowest);
}

static void read_solid_state_page(DeviceStatistics *stats, const uint8_t *page)
{
	// Table A.14: Percentage Used Endurance Indicator at 8, bits 7:0; may exceed 100, 255 means above 254.
	uint64_t value;
	if (!page_header_ok(page, 0x07))
		return;
	if ((stats->have_used = statistic(page, 8, &value)))
		stats->percent_used = (uint8_t)value;
	HLOG_I("devstat: solid state: percentage used %s%u", stats->have_used ? "" : "(none) ",
		stats->percent_used);
}

bool devstat_read_directory(DeviceStatistics *stats, const uint8_t *directory)
{
	// Table A.4: the SMART Logging Version word at 0, then the page count of log address n at byte 2n.
	const uint16_t version = ata_word(directory, 0);
	stats->log_pages = directory[2 * LOG_DEVICE_STATISTICS];
	HLOG_I("devstat: SMART log directory version %04X, log 04h has %u pages", version, stats->log_pages);
	if (!stats->log_pages) {
		snprintf(stats->note, sizeof stats->note, "No Device Statistics log");
		return false;
	}
	return true;
}

bool devstat_read_page_list(DeviceStatistics *stats, const uint8_t *page0)
{
	if (!page_header_ok(page0, 0x00)) {
		snprintf(stats->note, sizeof stats->note, "Device Statistics page 0 empty");
		return false;
	}
	stats->read = true;
	// Table A.9: the number of entries at byte 8, the page numbers from byte 9.
	const int entries = page0[8]; // at most 255, so the list stays inside the page
	char list[DEVSTAT_MAX_PAGES * 3 + 1] = "";
	for (int i = 0; i < entries && stats->page_count < DEVSTAT_MAX_PAGES; i++) {
		stats->pages[stats->page_count++] = page0[9 + i];
		snprintf(list + strlen(list), sizeof list - strlen(list), " %02X", page0[9 + i]);
	}
	HLOG_I("devstat: %d pages listed:%s", entries, list);
	return true;
}

uint8_t devstat_pages_wanted(const DeviceStatistics *stats)
{
	uint8_t last = 0;
	static const uint8_t wanted[] = { 0x01, 0x05, 0x07 };
	for (size_t i = 0; i < sizeof wanted; i++)
		if (page_listed(stats, wanted[i]) && wanted[i] >= last)
			last = wanted[i];
	if (!last)
		return 0;
	uint8_t count = (uint8_t)(last + 1);
	if (count > stats->log_pages) {
		HLOG_I("devstat: page %02X listed, but the directory gives the log %u pages", last, stats->log_pages);
		count = stats->log_pages;
	}
	return count;
}

void devstat_read_pages(DeviceStatistics *stats, const uint8_t *pages, uint8_t count)
{
	if (page_listed(stats, 0x01) && count > 0x01)
		read_general_page(stats, pages + 0x01 * SECTOR_BYTES);
	if (page_listed(stats, 0x05) && count > 0x05)
		read_temperature_page(stats, pages + 0x05 * SECTOR_BYTES);
	if (page_listed(stats, 0x07) && count > 0x07)
		read_solid_state_page(stats, pages + 0x07 * SECTOR_BYTES);
}

// ---- Derived values and the grade ----

void disk_derive_health(DiskInfo *info)
{
	const DeviceStatistics *stats = &info->devstat;
	if (stats->have_used) {
		info->have_wear = true;
		info->wear_percent = stats->percent_used;
		info->wear_source = SOURCE_DEVICE_STATISTICS;
	} else if (info->type == DRIVE_TYPE_SSD) {
		// The normalized value of a vendor's wear attribute counts down from 100: B1 (Samsung), CA (Crucial / Micron),
		// E7 or E9 (others).
		static const uint8_t ids[] = { 0xB1, 0xCA, 0xE7, 0xE9 };
		for (size_t i = 0; i < sizeof ids && !info->have_wear; i++) {
			const SmartAttribute *attribute = smart_find(info, ids[i]);
			if (!attribute || attribute->value > 100)
				continue;
			info->have_wear = true;
			info->wear_percent = (uint16_t)(100 - attribute->value);
			info->wear_source = SOURCE_ATTRIBUTE;
			info->wear_attribute = ids[i];
		}
	}
	if (stats->have_written) {
		info->written_source = SOURCE_DEVICE_STATISTICS;
		info->written_bytes = stats->sectors_written * info->logical_sector_bytes;
	} else {
		const SmartAttribute *f1 = smart_find(info, 0xF1);
		// F1's unit is known only for Samsung: 512-byte LBAs.
		if (f1 && strncmp(info->model, "Samsung", 7) == 0) {
			info->written_source = SOURCE_ATTRIBUTE;
			info->written_bytes = f1->raw * 512;
		} else if (f1) {
			info->written_source = SOURCE_ATTRIBUTE_RAW;
			info->written_raw = f1->raw;
		}
	}
	if (!info->have_temperature && stats->have_temperature && stats->temperature > 0) {
		info->have_temperature = true;
		info->temperature = (uint8_t)stats->temperature;
		info->temperature_from_log = true;
	}
	if (info->have_temperature && !info->have_temperature_range && stats->have_highest && stats->have_lowest &&
		stats->lowest > 0 && stats->lowest <= info->temperature && info->temperature <= stats->highest) {
		info->have_temperature_range = true;
		info->temperature_min = (uint8_t)stats->lowest;
		info->temperature_max = (uint8_t)stats->highest;
		info->temperature_range_from_log = true;
	}
	char wear[48], written[48];
	disk_wear_text(info, wear, sizeof wear);
	disk_written_text(info, written, sizeof written);
	HLOG_I("disk: life used %s; written %s", wear, written);
}

void disk_type_text(const DiskInfo *disk, char *out, size_t out_bytes)
{
	if (disk->type == DRIVE_TYPE_SSD)
		snprintf(out, out_bytes, "SSD%s", disk->trim ? " (TRIM)" : "");
	else if (disk->type == DRIVE_TYPE_HDD)
		snprintf(out, out_bytes, "HDD, %u rpm", disk->rpm);
	else
		snprintf(out, out_bytes, "unknown");
}

void disk_wear_text(const DiskInfo *disk, char *out, size_t out_bytes)
{
	if (!disk->have_wear)
		snprintf(out, out_bytes, "-");
	else if (disk->wear_source == SOURCE_DEVICE_STATISTICS)
		snprintf(out, out_bytes, "%u%%  (Device Statistics)", disk->wear_percent);
	else
		snprintf(out, out_bytes, "%u%%  (approx., attribute %02X)", disk->wear_percent, disk->wear_attribute);
}

static void bytes_text(uint64_t bytes, char *out, size_t out_bytes)
{
	if (bytes >= 1000000000000ull)
		snprintf(out, out_bytes, "%.2f TB", (double)bytes / 1e12);
	else
		snprintf(out, out_bytes, "%.1f GB", (double)bytes / 1e9);
}

void disk_written_text(const DiskInfo *disk, char *out, size_t out_bytes)
{
	char amount[32];
	switch (disk->written_source) {
	case SOURCE_DEVICE_STATISTICS:
		bytes_text(disk->written_bytes, amount, sizeof amount);
		snprintf(out, out_bytes, "%s  (Device Statistics)", amount);
		break;
	case SOURCE_ATTRIBUTE:
		bytes_text(disk->written_bytes, amount, sizeof amount);
		snprintf(out, out_bytes, "%s  (approx., F1 x 512 B)", amount);
		break;
	case SOURCE_ATTRIBUTE_RAW:
		snprintf(out, out_bytes, "F1 raw %llu (unit unknown)", (unsigned long long)disk->written_raw);
		break;
	default: snprintf(out, out_bytes, "-"); break;
	}
}

bool disk_power_on_hours(const DiskInfo *disk, uint32_t *hours)
{
	const SmartAttribute *attribute = smart_find(disk, 0x09);
	if (attribute) {
		*hours = (uint32_t)attribute->raw;
		return true;
	}
	if (disk->devstat.have_hours) {
		*hours = disk->devstat.power_on_hours;
		return true;
	}
	return false;
}

// Health the way CrystalDiskInfo judges it: Bad if a value is at or below a non-zero threshold or the drive says a
// threshold is exceeded, Caution if a sector counter is above zero, else Good. An SSD's life used joins it: caution
// from 90%, bad from 100%.
void disk_grade(DiskInfo *info)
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
	if (info->have_wear) {
		const Grade wear = info->wear_percent >= 100 ? GRADE_BAD : info->wear_percent >= 90 ? GRADE_CAUTION : GRADE_GOOD;
		if (wear > info->grade) {
			info->grade = wear;
			if (info->wear_source == SOURCE_DEVICE_STATISTICS)
				snprintf(info->grade_reason, sizeof info->grade_reason, "Life used %u%%%s", info->wear_percent,
					wear == GRADE_BAD ? ": rated endurance reached" : "");
			else
				snprintf(info->grade_reason, sizeof info->grade_reason, "Life used ~%u%% (attribute %02X)%s",
					info->wear_percent, info->wear_attribute, wear == GRADE_BAD ? ": rated endurance reached" : "");
		}
	}
	if (info->smart_status == SMART_STATUS_FAILING) {
		info->grade = GRADE_BAD;
		snprintf(info->grade_reason, sizeof info->grade_reason, "Drive reports a SMART threshold exceeded");
	}
}
