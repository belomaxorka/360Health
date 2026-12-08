// Parsing and grading: the two real drives' dumps (console run 9), then synthetic edge cases.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ata_parse.h"
#include "check.h"
#include "health.h"
#include "hlog.h"
#include "host.h"
#include "dvd_parse.h"
#include "flash_parse.h"

// ---- Building dumps ----

static void put_word(uint8_t *data, int index, uint16_t value)
{
	data[index * 2] = (uint8_t)value;
	data[index * 2 + 1] = (uint8_t)(value >> 8);
}

// An ATA string: two characters a word, the first in the high byte, space-padded.
static void put_string(uint8_t *data, int first_word, int words, const char *text)
{
	const size_t length = strlen(text);
	for (int i = 0; i < words * 2; i++) {
		const uint8_t c = (size_t)i < length ? (uint8_t)text[i] : ' ';
		data[(first_word + i / 2) * 2 + (i % 2 ? 0 : 1)] = c;
	}
}

static void put_attribute(uint8_t *data, int slot, uint8_t id, uint8_t value, uint8_t worst, uint64_t raw)
{
	uint8_t *entry = data + 2 + slot * 12;
	entry[0] = id;
	entry[1] = 0x32;
	entry[3] = value;
	entry[4] = worst;
	for (int b = 0; b < 6; b++)
		entry[5 + b] = (uint8_t)(raw >> (8 * b));
}

static void put_threshold(uint8_t *thresholds, int slot, uint8_t id, uint8_t threshold)
{
	thresholds[2 + slot * 12] = id;
	thresholds[2 + slot * 12 + 1] = threshold;
}

static void put_qword(uint8_t *data, uint64_t value)
{
	for (int b = 0; b < 8; b++)
		data[b] = (uint8_t)(value >> (8 * b));
}

enum { SUPPORTED_VALID = 0xC0 };

static uint64_t statistic(uint8_t flags, uint64_t value)
{
	return (uint64_t)flags << 56 | value;
}

static void page_header(uint8_t *page, uint8_t number)
{
	put_qword(page, 0x0001 | (uint64_t)number << 16);
}

// A drive that answers everything with nothing in it: an SSD with SMART on, passing, an empty table, no log 04h.
static void synthetic(Dumps *dumps)
{
	memset(dumps, 0, sizeof *dumps);
	put_string(dumps->identify, 27, 20, "Synthetic Drive");
	put_string(dumps->identify, 23, 4, "FW1");
	put_word(dumps->identify, 100, 0x1000);
	put_word(dumps->identify, 82, 1);
	put_word(dumps->identify, 85, 1);
	put_word(dumps->identify, 217, 0x0001);
	dumps->status[0] = 0x4F;
	dumps->status[1] = 0xC2;
	dumps->have_smart = dumps->have_thresholds = true;
}

// Device Statistics with pages 0-7, listing 1, 5 and 7, each a header and no statistics.
static void with_devstat(Dumps *dumps)
{
	dumps->log_directory[0] = 1;
	dumps->log_directory[2 * 0x04] = 8;
	dumps->devstat_bytes = 8 * 512;
	page_header(dumps->devstat, 0x00);
	const uint8_t listed[] = { 0x00, 0x01, 0x05, 0x07 };
	dumps->devstat[8] = sizeof listed;
	memcpy(dumps->devstat + 9, listed, sizeof listed);
	page_header(dumps->devstat + 1 * 512, 0x01);
	page_header(dumps->devstat + 5 * 512, 0x05);
	page_header(dumps->devstat + 7 * 512, 0x07);
}

// ---- The real drives ----

static void test_hdd_fixture(void)
{
	CHECK_CONTEXT("console A, ST500LM012");
	Dumps dumps;
	DiskInfo disk;
	fixture_load("hdd-st500lm012", &dumps);
	hlog_level = HLOG_INFO;
	log_clear();
	fixture_disk(&dumps, &disk);
	hlog_level = HLOG_OFF;

	CHECK(disk.identified);
	CHECK_STR(disk.model, "ST500LM012 HN-M500MBB");
	CHECK_STR(disk.firmware, "2BA30001");
	CHECK_STR(disk.serial, "");
	CHECK_INT(disk.sectors, 976773168);
	CHECK(disk.smart_supported && disk.smart_enabled);
	CHECK_INT(disk.type, DRIVE_TYPE_HDD);
	CHECK_INT(disk.rpm, 5400);
	CHECK(!disk.trim);
	CHECK_INT(disk.logical_sector_bytes, 512);
	CHECK_INT(disk.smart_status, SMART_STATUS_PASSED);
	CHECK_INT(disk.attribute_count, 22);
	char text[64];
	disk_type_text(&disk, text, sizeof text);
	CHECK_STR(text, "HDD, 5400 rpm");

	CHECK(disk.have_temperature && disk.have_temperature_range);
	CHECK_INT(disk.temperature, 43);
	CHECK_INT(disk.temperature_min, 27);
	CHECK_INT(disk.temperature_max, 54);
	CHECK(!disk.temperature_from_log && !disk.temperature_range_from_log);
	const SmartAttribute *c2 = smart_find(&disk, 0xC2);
	CHECK(c2 != NULL);
	if (c2) {
		smart_raw_text(c2, text, sizeof text);
		CHECK_STR(text, "43 C (27-54)");
		CHECK_INT(c2->raw, 231930003499ull);
	}
	uint32_t hours = 0;
	CHECK(disk_power_on_hours(&disk, &hours));
	CHECK_INT(hours, 42);
	const SmartAttribute *spin = smart_find(&disk, 0x03);
	CHECK(spin && spin->value == 94 && spin->worst == 93 && spin->threshold == 25 && spin->raw == 1864);

	// No Device Statistics log on this drive (run 7): nothing derived, and no F1.
	CHECK(!disk.devstat.read);
	CHECK_INT(disk.devstat.log_pages, 0);
	CHECK_STR(disk.devstat.note, "No Device Statistics log");
	CHECK(!disk.have_wear);
	CHECK_INT(disk.written_source, SOURCE_NONE);
	disk_wear_text(&disk, text, sizeof text);
	CHECK_STR(text, "-");
	disk_written_text(&disk, text, sizeof text);
	CHECK_STR(text, "-");

	CHECK_INT(disk.grade, GRADE_GOOD);
	CHECK_STR(disk.grade_reason, "All attributes within limits");
	for (int i = 0; i < disk.attribute_count; i++)
		CHECK_INT(disk.attributes[i].grade, GRADE_GOOD);

	// The log lines are the console's own (logs/360Health-rgh-debug-2.log): the split changed none of them.
	static const char *const lines[] = {
		"disk: ST500LM012 HN-M500MBB, fw 2BA30001, 976773168 sectors, SMART supported 1, enabled 1",
		"disk: word 217 = 0x1518 (rpm), TRIM 0, 512-byte logical sectors",
		"smart: ID  name                        cur wst thr  raw",
		"smart: 01  Raw Read Error Rate         100 100  51  0",
		"smart: 03  Spin-Up Time                 94  93  25  1864",
		"smart: 09  Power-On Hours              100 100   0  42",
		"smart: C2  Temperature                  57  46   0  231930003499",
		"smart: E1  Load/Unload Cycle Count     100 100   0  1187",
		"devstat: SMART log directory version 0001, log 04h has 0 pages",
		"disk: life used -; written -",
	};
	for (size_t i = 0; i < sizeof lines / sizeof *lines; i++)
		CHECK_REPORT(log_has_line(lines[i]), "log line missing: %s", lines[i]);
	CHECK_CONTEXT("%s", "");
}

static void test_ssd_fixture(void)
{
	CHECK_CONTEXT("console B, Samsung 870 EVO");
	Dumps dumps;
	DiskInfo disk;
	fixture_load("ssd-870evo", &dumps);
	hlog_level = HLOG_INFO;
	log_clear();
	fixture_disk(&dumps, &disk);
	hlog_level = HLOG_OFF;

	CHECK_STR(disk.model, "Samsung SSD 870 EVO 1TB");
	CHECK_STR(disk.firmware, "SVT03B6Q");
	CHECK_STR(disk.serial, "");
	CHECK_INT(disk.sectors, 1953525168);
	CHECK_INT(disk.type, DRIVE_TYPE_SSD);
	CHECK(disk.trim);
	CHECK_INT(disk.logical_sector_bytes, 512);
	char text[64];
	disk_type_text(&disk, text, sizeof text);
	CHECK_STR(text, "SSD (TRIM)");
	CHECK_INT(disk.smart_status, SMART_STATUS_PASSED);
	CHECK_INT(disk.attribute_count, 15);

	// BE: 32 C with no range (Samsung leaves bytes 2 and 4 zero); the range comes from the log.
	const SmartAttribute *be = smart_find(&disk, 0xBE);
	CHECK(be != NULL);
	if (be) {
		smart_raw_text(be, text, sizeof text);
		CHECK_STR(text, "32 C");
	}
	CHECK(disk.have_temperature && disk.have_temperature_range);
	CHECK_INT(disk.temperature, 32);
	CHECK(!disk.temperature_from_log && disk.temperature_range_from_log);
	CHECK_INT(disk.temperature_min, 29);
	CHECK_INT(disk.temperature_max, 44);

	const DeviceStatistics *stats = &disk.devstat;
	CHECK(stats->read);
	CHECK_INT(stats->log_pages, 8);
	CHECK_INT(stats->page_count, 6);
	static const uint8_t pages[] = { 0x00, 0x01, 0x04, 0x05, 0x06, 0x07 };
	for (int i = 0; i < 6; i++)
		CHECK_INT(stats->pages[i], pages[i]);
	CHECK(stats->have_hours && stats->have_written && stats->have_read);
	CHECK_INT(stats->power_on_hours, 32);
	CHECK_INT(stats->sectors_written, 450054992);
	CHECK_INT(stats->sectors_read, 635391779);
	CHECK(stats->have_temperature && stats->have_highest && stats->have_lowest);
	CHECK_INT(stats->temperature, 32);
	CHECK_INT(stats->highest, 44);
	CHECK_INT(stats->lowest, 29);
	CHECK(stats->have_used);
	CHECK_INT(stats->percent_used, 0);
	CHECK_STR(stats->note, "");

	CHECK(disk.have_wear);
	CHECK_INT(disk.wear_percent, 0);
	CHECK_INT(disk.wear_source, SOURCE_DEVICE_STATISTICS);
	CHECK_INT(disk.written_source, SOURCE_DEVICE_STATISTICS);
	CHECK_INT(disk.written_bytes, 450054992ull * 512);
	disk_wear_text(&disk, text, sizeof text);
	CHECK_STR(text, "0%  (Device Statistics)");
	disk_written_text(&disk, text, sizeof text);
	CHECK_STR(text, "230.4 GB  (Device Statistics)");
	uint32_t hours = 0;
	CHECK(disk_power_on_hours(&disk, &hours));
	CHECK_INT(hours, 32);
	const SmartAttribute *f1 = smart_find(&disk, 0xF1);
	CHECK(f1 && f1->raw == 450052464);
	CHECK_INT(disk.grade, GRADE_GOOD);
	CHECK_STR(disk.grade_reason, "All attributes within limits");

	static const char *const lines[] = {
		"disk: Samsung SSD 870 EVO 1TB, fw SVT03B6Q, 1953525168 sectors, SMART supported 1, enabled 1",
		"disk: word 217 = 0x0001 (SSD), TRIM 1, 512-byte logical sectors",
		"smart: 05  Reallocated Sectors         100 100  10  0",
		"smart: BE  Airflow Temperature          68  56   0  32",
		"smart: F1  Total LBAs Written           99  99   0  450052464",
		"smart: FC  Vendor specific             100 100   0  0",
		"devstat: SMART log directory version 0001, log 04h has 8 pages",
		"devstat: 6 pages listed: 00 01 04 05 06 07",
		"devstat: general: power-on hours 32, sectors written 450054992, read 635391779",
		"devstat: temperature: current 32, highest 44, lowest 29",
		"devstat: solid state: percentage used 0",
		"disk: life used 0%  (Device Statistics); written 230.4 GB  (Device Statistics)",
	};
	for (size_t i = 0; i < sizeof lines / sizeof *lines; i++)
		CHECK_REPORT(log_has_line(lines[i]), "log line missing: %s", lines[i]);
	CHECK_CONTEXT("%s", "");
}

// ---- IDENTIFY ----

static void test_identify(void)
{
	Dumps dumps;
	DiskInfo disk;
	char out[41];

	CHECK_CONTEXT("ata_string");
	uint8_t raw[16] = { 0 };
	put_string(raw, 0, 8, "  AB C  ");
	ata_string(raw, 0, 8, out);
	CHECK_STR(out, "AB C");
	memset(raw, 0, sizeof raw);
	ata_string(raw, 0, 8, out);
	CHECK_STR(out, "");

	CHECK_CONTEXT("model with control bytes");
	synthetic(&dumps);
	put_string(dumps.identify, 27, 20, "Bad\x01Model\x7F\xC3");
	fixture_disk(&dumps, &disk);
	CHECK(!disk.identified);
	CHECK_STR(disk.error, "IDENTIFY [handle]: data is not IDENTIFY");
	CHECK_INT(disk.grade, GRADE_UNKNOWN);
	CHECK_STR(disk.grade_reason, "Drive not reached");
	ata_string(dumps.identify, 27, 20, out);
	CHECK_STR(out, "Bad?Model??");

	CHECK_CONTEXT("empty model");
	synthetic(&dumps);
	put_string(dumps.identify, 27, 20, "");
	CHECK(!ata_looks_like_identify(dumps.identify));

	CHECK_CONTEXT("all zeros");
	memset(dumps.identify, 0, sizeof dumps.identify);
	CHECK(!ata_looks_like_identify(dumps.identify));

	CHECK_CONTEXT("LBA28 only");
	synthetic(&dumps);
	put_word(dumps.identify, 100, 0);
	put_word(dumps.identify, 60, 0xFFFF);
	put_word(dumps.identify, 61, 0x0FFF);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.sectors, 0x0FFFFFFF);

	CHECK_CONTEXT("LBA48 wins");
	put_word(dumps.identify, 100, 0x5678);
	put_word(dumps.identify, 101, 0x1234);
	put_word(dumps.identify, 102, 0x0001);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.sectors, 0x000112345678ull);

	CHECK_CONTEXT("rotation rate");
	static const struct {
		uint16_t word;
		DriveType type;
		uint16_t rpm;
	} rotations[] = {
		{ 0x0000, DRIVE_TYPE_UNKNOWN, 0 },
		{ 0x0001, DRIVE_TYPE_SSD, 0 },
		{ 0x0002, DRIVE_TYPE_UNKNOWN, 0 },
		{ 0x0400, DRIVE_TYPE_UNKNOWN, 0 },
		{ 0x0401, DRIVE_TYPE_HDD, 0x0401 },
		{ 0x1C20, DRIVE_TYPE_HDD, 7200 },
		{ 0xFFFE, DRIVE_TYPE_HDD, 0xFFFE },
		{ 0xFFFF, DRIVE_TYPE_UNKNOWN, 0 },
	};
	for (size_t i = 0; i < sizeof rotations / sizeof *rotations; i++) {
		synthetic(&dumps);
		put_word(dumps.identify, 217, rotations[i].word);
		fixture_disk(&dumps, &disk);
		CHECK_CONTEXT("rotation 0x%04X", rotations[i].word);
		CHECK_INT(disk.type, rotations[i].type);
		CHECK_INT(disk.rpm, rotations[i].rpm);
	}
	char text[32];
	disk_type_text(&disk, text, sizeof text);
	CHECK_STR(text, "unknown");

	CHECK_CONTEXT("TRIM and logical sector size");
	synthetic(&dumps);
	put_word(dumps.identify, 169, 1);
	put_word(dumps.identify, 106, 0x5000); // valid (01b in 15:14), bit 12: words 117-118 count
	put_word(dumps.identify, 117, 2048);
	fixture_disk(&dumps, &disk);
	CHECK(disk.trim);
	CHECK_INT(disk.logical_sector_bytes, 4096);
	put_word(dumps.identify, 106, 0xD000); // bits 15:14 = 11b: word 106 not valid
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.logical_sector_bytes, 512);
	put_word(dumps.identify, 106, 0x5000);
	put_word(dumps.identify, 117, 0);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.logical_sector_bytes, 512);

	CHECK_CONTEXT("SMART supported, enabled");
	synthetic(&dumps);
	put_word(dumps.identify, 85, 0);
	with_devstat(&dumps);
	fixture_disk(&dumps, &disk);
	CHECK(disk.smart_supported && !disk.smart_enabled);
	CHECK(!disk.devstat.read); // the log is read only with SMART enabled
	CHECK_CONTEXT("%s", "");
}

// ---- SMART ----

static void test_smart_status(void)
{
	CHECK_CONTEXT("SMART RETURN STATUS");
	CHECK_INT(ata_smart_status(0x4F, 0xC2), SMART_STATUS_PASSED);
	CHECK_INT(ata_smart_status(0xF4, 0x2C), SMART_STATUS_FAILING);
	CHECK_INT(ata_smart_status(0x00, 0x00), SMART_STATUS_UNKNOWN);
	CHECK_INT(ata_smart_status(0xC2, 0x4F), SMART_STATUS_UNKNOWN);
	CHECK_INT(ata_smart_status(0x2C, 0xF4), SMART_STATUS_UNKNOWN);
	CHECK_STR(smart_status_name(SMART_STATUS_PASSED), "PASSED");
	CHECK_STR(smart_status_name(SMART_STATUS_FAILING), "FAILING");
	CHECK_STR(smart_status_name(SMART_STATUS_UNKNOWN), "unknown");

	Dumps dumps;
	DiskInfo disk;
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0x09, 100, 100, 5);
	dumps.status[0] = 0xF4;
	dumps.status[1] = 0x2C;
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.smart_status, SMART_STATUS_FAILING);
	CHECK_INT(disk.grade, GRADE_BAD);
	CHECK_STR(disk.grade_reason, "Drive reports a SMART threshold exceeded");

	CHECK_CONTEXT("failing, no SMART data");
	dumps.have_smart = false;
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.grade, GRADE_BAD);
	CHECK_STR(disk.grade_reason, "SMART data not available");
	CHECK_CONTEXT("passing, no SMART data");
	dumps.status[0] = 0x4F;
	dumps.status[1] = 0xC2;
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.grade, GRADE_UNKNOWN);
	CHECK_INT(disk.attribute_count, 0);
	CHECK_CONTEXT("%s", "");
}

static void test_smart_table(void)
{
	Dumps dumps;
	DiskInfo disk;

	CHECK_CONTEXT("empty table");
	synthetic(&dumps);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.attribute_count, 0);
	CHECK(disk.have_smart);
	CHECK_INT(disk.grade, GRADE_GOOD);
	CHECK(!disk.have_temperature);
	uint32_t hours = 7;
	CHECK(!disk_power_on_hours(&disk, &hours));

	CHECK_CONTEXT("all 30 slots");
	synthetic(&dumps);
	for (int i = 0; i < SMART_MAX_ATTRIBUTES; i++) {
		put_attribute(dumps.smart_data, i, (uint8_t)(0x20 + i), 100, 100, (uint64_t)i);
		put_threshold(dumps.smart_thresholds, SMART_MAX_ATTRIBUTES - 1 - i, (uint8_t)(0x20 + i), (uint8_t)i);
	}
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.attribute_count, 30);
	CHECK_INT(disk.attributes[29].id, 0x20 + 29);
	CHECK_INT(disk.attributes[29].threshold, 29); // thresholds matched by ID, not by slot
	CHECK_INT(disk.attributes[29].raw, 29);
	CHECK_INT(disk.grade, GRADE_GOOD);

	CHECK_CONTEXT("ID 0 in the middle");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0x01, 100, 100, 0);
	put_attribute(dumps.smart_data, 2, 0x09, 100, 100, 1234);
	put_attribute(dumps.smart_data, 29, 0xC7, 200, 200, 0);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.attribute_count, 3);
	CHECK_INT(disk.attributes[0].id, 0x01);
	CHECK_INT(disk.attributes[1].id, 0x09);
	CHECK_INT(disk.attributes[2].id, 0xC7);
	CHECK(disk_power_on_hours(&disk, &hours));
	CHECK_INT(hours, 1234);

	CHECK_CONTEXT("no thresholds");
	put_threshold(dumps.smart_thresholds, 0, 0x01, 200);
	dumps.have_thresholds = false;
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.attributes[0].threshold, 0);
	CHECK_INT(disk.grade, GRADE_GOOD);

	CHECK_CONTEXT("raw bytes little-endian");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0x09, 100, 100, 0x0000BBAA00112233ull);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.attributes[0].raw, 0x0000BBAA00112233ull);
	char text[32];
	smart_raw_text(&disk.attributes[0], text, sizeof text);
	CHECK_STR(text, "206338819957299");
	CHECK_STR(smart_name(0x09), "Power-On Hours");
	CHECK_STR(smart_name(0xFC), "Vendor specific");
	CHECK_CONTEXT("%s", "");
}

static void test_thresholds(void)
{
	Dumps dumps;
	DiskInfo disk;
	static const struct {
		uint8_t value, threshold;
		Grade grade;
	} cases[] = {
		{ 11, 10, GRADE_GOOD }, // just above
		{ 10, 10, GRADE_BAD }, // at the threshold
		{ 9, 10, GRADE_BAD },
		{ 0, 0, GRADE_GOOD }, // threshold 0: no threshold
		{ 1, 0, GRADE_GOOD },
		{ 255, 254, GRADE_GOOD },
		{ 254, 254, GRADE_BAD },
	};
	for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
		CHECK_CONTEXT("value %u, threshold %u", cases[i].value, cases[i].threshold);
		synthetic(&dumps);
		put_attribute(dumps.smart_data, 0, 0x01, cases[i].value, cases[i].value, 0);
		put_threshold(dumps.smart_thresholds, 0, 0x01, cases[i].threshold);
		fixture_disk(&dumps, &disk);
		CHECK_INT(disk.attributes[0].grade, cases[i].grade);
		CHECK_INT(disk.grade, cases[i].grade);
	}
	CHECK_CONTEXT("bad reason");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0x01, 10, 10, 0);
	put_threshold(dumps.smart_thresholds, 0, 0x01, 10);
	fixture_disk(&dumps, &disk);
	CHECK_STR(disk.grade_reason, "Raw Read Error Rate at threshold (10 <= 10)");

	CHECK_CONTEXT("bad beats caution, the first bad names it");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0x05, 100, 100, 3);
	put_attribute(dumps.smart_data, 1, 0x03, 20, 20, 0);
	put_attribute(dumps.smart_data, 2, 0x07, 30, 30, 0);
	put_threshold(dumps.smart_thresholds, 0, 0x03, 25);
	put_threshold(dumps.smart_thresholds, 1, 0x07, 51);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.grade, GRADE_BAD);
	CHECK_STR(disk.grade_reason, "Spin-Up Time at threshold (20 <= 25)");
	CHECK_CONTEXT("%s", "");
}

static void test_sector_counters(void)
{
	Dumps dumps;
	DiskInfo disk;
	static const struct {
		uint8_t id;
		uint64_t raw;
		Grade grade;
	} cases[] = {
		{ 0x05, 0, GRADE_GOOD },
		{ 0x05, 1, GRADE_CAUTION },
		{ 0xC5, 8, GRADE_CAUTION },
		{ 0xC6, 0xFFFFFFFFull, GRADE_CAUTION },
		{ 0x05, 0xFFFF00000000ull, GRADE_GOOD }, // junk in the high bytes only
		{ 0xC5, 0xABCD00000001ull, GRADE_CAUTION }, // junk, and one sector
		{ 0x01, 500, GRADE_GOOD }, // not a sector counter
		{ 0xC7, 500, GRADE_GOOD }, // CRC errors: shown, not graded
	};
	for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
		CHECK_CONTEXT("attribute %02X raw 0x%llX", cases[i].id, (unsigned long long)cases[i].raw);
		synthetic(&dumps);
		put_attribute(dumps.smart_data, 0, cases[i].id, 100, 100, cases[i].raw);
		fixture_disk(&dumps, &disk);
		CHECK_INT(disk.attributes[0].grade, cases[i].grade);
		CHECK_INT(disk.grade, cases[i].grade);
	}
	CHECK_CONTEXT("caution reason: the low 32 bits");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xC5, 100, 100, 0xABCD00000001ull);
	fixture_disk(&dumps, &disk);
	CHECK_STR(disk.grade_reason, "Pending Sectors: 1");
	CHECK_CONTEXT("%s", "");
}

static void test_temperatures(void)
{
	Dumps dumps;
	DiskInfo disk;
	char text[32];

	CHECK_CONTEXT("C2 with a range");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xC2, 57, 46, 0x0036001B002Bull);
	fixture_disk(&dumps, &disk);
	CHECK(disk.have_temperature && disk.have_temperature_range);
	CHECK_INT(disk.temperature, 43);
	CHECK_INT(disk.temperature_min, 27);
	CHECK_INT(disk.temperature_max, 54);
	smart_raw_text(&disk.attributes[0], text, sizeof text);
	CHECK_STR(text, "43 C (27-54)");

	CHECK_CONTEXT("BE without a range (Samsung: bytes 2 and 4 zero)");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xBE, 68, 56, 32);
	fixture_disk(&dumps, &disk);
	CHECK(disk.have_temperature && !disk.have_temperature_range);
	CHECK_INT(disk.temperature, 32);
	smart_raw_text(&disk.attributes[0], text, sizeof text);
	CHECK_STR(text, "32 C");

	CHECK_CONTEXT("a range that does not hold the current value");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xC2, 57, 46, 0x0028002D0032ull); // 50, min 45, max 40
	fixture_disk(&dumps, &disk);
	CHECK(disk.have_temperature && !disk.have_temperature_range);
	smart_raw_text(&disk.attributes[0], text, sizeof text);
	CHECK_STR(text, "50 C");

	CHECK_CONTEXT("byte 0 zero or 100+: a plain number");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xC2, 57, 46, 0x0100ull);
	put_attribute(dumps.smart_data, 1, 0xBE, 57, 46, 100);
	fixture_disk(&dumps, &disk);
	CHECK(!disk.have_temperature);
	smart_raw_text(&disk.attributes[0], text, sizeof text);
	CHECK_STR(text, "256");
	smart_raw_text(&disk.attributes[1], text, sizeof text);
	CHECK_STR(text, "100");

	CHECK_CONTEXT("C2 wins over BE, whichever comes first");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xBE, 60, 60, 40);
	put_attribute(dumps.smart_data, 1, 0xC2, 60, 60, 35);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.temperature, 35);
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xC2, 60, 60, 35);
	put_attribute(dumps.smart_data, 1, 0xBE, 60, 60, 40);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.temperature, 35);
	CHECK_CONTEXT("%s", "");
}

// ---- Device Statistics ----

static void test_devstat(void)
{
	Dumps dumps;
	DiskInfo disk;
	uint8_t *page1, *page5, *page7;
#define PAGES() (page1 = dumps.devstat + 512, page5 = dumps.devstat + 5 * 512, page7 = dumps.devstat + 7 * 512)

	CHECK_CONTEXT("supported and valid");
	synthetic(&dumps);
	with_devstat(&dumps);
	PAGES();
	put_qword(page1 + 16, statistic(SUPPORTED_VALID, 0xAB00001234ull)); // hours: bits 31:0
	put_qword(page1 + 24, statistic(0xE0, 0xFFFF000000000010ull & 0x00FFFFFFFFFFFFFFull)); // written: bits 47:0
	put_qword(page1 + 40, statistic(SUPPORTED_VALID, 77));
	put_qword(page5 + 8, statistic(SUPPORTED_VALID, 0xD8)); // -40
	put_qword(page5 + 32, statistic(SUPPORTED_VALID, 125));
	put_qword(page5 + 40, statistic(SUPPORTED_VALID, 0xD7)); // -41: not a reading
	put_qword(page7 + 8, statistic(0xE0, 3));
	fixture_disk(&dumps, &disk);
	const DeviceStatistics *stats = &disk.devstat;
	CHECK(stats->read);
	CHECK(stats->have_hours && stats->power_on_hours == 0x1234);
	CHECK(stats->have_written);
	CHECK_INT(stats->sectors_written, 0x10);
	CHECK(stats->have_read && stats->sectors_read == 77);
	CHECK(stats->have_temperature && stats->temperature == -40);
	CHECK(stats->have_highest && stats->highest == 125);
	CHECK(!stats->have_lowest);
	CHECK(stats->have_used && stats->percent_used == 3);
	// A temperature at or below 0 is not shown as the drive's.
	CHECK(!disk.have_temperature);

	CHECK_CONTEXT("flags: supported but not valid, valid but not supported");
	synthetic(&dumps);
	with_devstat(&dumps);
	PAGES();
	put_qword(page1 + 16, statistic(0x80, 10));
	put_qword(page1 + 24, statistic(0x40, 10));
	put_qword(page1 + 40, statistic(0x00, 10));
	put_qword(page5 + 8, statistic(0x80, 30));
	put_qword(page7 + 8, statistic(0x40, 50));
	fixture_disk(&dumps, &disk);
	CHECK(disk.devstat.read);
	CHECK(!disk.devstat.have_hours && !disk.devstat.have_written && !disk.devstat.have_read);
	CHECK(!disk.devstat.have_temperature && !disk.devstat.have_used);

	CHECK_CONTEXT("an unsupported page reads as zeros");
	synthetic(&dumps);
	with_devstat(&dumps);
	PAGES();
	memset(page7, 0, 512);
	put_qword(page1 + 16, statistic(SUPPORTED_VALID, 5));
	hlog_level = HLOG_INFO;
	log_clear();
	fixture_disk(&dumps, &disk);
	hlog_level = HLOG_OFF;
	CHECK(disk.devstat.have_hours);
	CHECK(!disk.devstat.have_used);
	CHECK(log_has_line("devstat: page 07 header: revision 0000, page 00: not used"));

	CHECK_CONTEXT("a page header with the wrong page number");
	synthetic(&dumps);
	with_devstat(&dumps);
	PAGES();
	page_header(page1, 0x02);
	put_qword(page1 + 16, statistic(SUPPORTED_VALID, 5));
	fixture_disk(&dumps, &disk);
	CHECK(!disk.devstat.have_hours);

	CHECK_CONTEXT("page 0 empty");
	synthetic(&dumps);
	with_devstat(&dumps);
	memset(dumps.devstat, 0, 512);
	fixture_disk(&dumps, &disk);
	CHECK(!disk.devstat.read);
	CHECK_STR(disk.devstat.note, "Device Statistics page 0 empty");

	CHECK_CONTEXT("page 0 not readable");
	synthetic(&dumps);
	with_devstat(&dumps);
	dumps.devstat_bytes = 0;
	fixture_disk(&dumps, &disk);
	CHECK_STR(disk.devstat.note, "Device Statistics page 0 not readable");

	CHECK_CONTEXT("pages wanted");
	DeviceStatistics only = { 0 };
	only.log_pages = 8;
	CHECK_INT(devstat_pages_wanted(&only), 0);
	only.pages[only.page_count++] = 0x00;
	only.pages[only.page_count++] = 0x04;
	CHECK_INT(devstat_pages_wanted(&only), 0);
	only.pages[only.page_count++] = 0x01;
	CHECK_INT(devstat_pages_wanted(&only), 2);
	only.pages[only.page_count++] = 0x05;
	CHECK_INT(devstat_pages_wanted(&only), 6);
	only.pages[only.page_count++] = 0x07;
	CHECK_INT(devstat_pages_wanted(&only), 8);
	only.log_pages = 3; // listed past the log's size: cut to it
	CHECK_INT(devstat_pages_wanted(&only), 3);
	only.log_pages = 1;
	CHECK_INT(devstat_pages_wanted(&only), 1);

	CHECK_CONTEXT("listed past the log's size");
	synthetic(&dumps);
	with_devstat(&dumps);
	PAGES();
	dumps.log_directory[8] = 2;
	put_qword(page1 + 16, statistic(SUPPORTED_VALID, 9));
	put_qword(page7 + 8, statistic(SUPPORTED_VALID, 50));
	fixture_disk(&dumps, &disk);
	CHECK(disk.devstat.have_hours);
	CHECK(!disk.devstat.have_used);

	CHECK_CONTEXT("255 entries in page 0");
	synthetic(&dumps);
	with_devstat(&dumps);
	dumps.devstat[8] = 255;
	for (int i = 0; i < 255; i++)
		dumps.devstat[9 + i] = (uint8_t)i;
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.devstat.page_count, DEVSTAT_MAX_PAGES);

	CHECK_CONTEXT("no log 04h");
	synthetic(&dumps);
	fixture_disk(&dumps, &disk);
	CHECK(!disk.devstat.read);
	CHECK_STR(disk.devstat.note, "No Device Statistics log");
	CHECK_CONTEXT("%s", "");
#undef PAGES
}

// ---- Life used, data written, and the fallbacks ----

static void test_wear(void)
{
	Dumps dumps;
	DiskInfo disk;
	static const struct {
		uint8_t percent;
		Grade grade;
		const char *reason;
	} cases[] = {
		{ 0, GRADE_GOOD, "All attributes within limits" },
		{ 89, GRADE_GOOD, "All attributes within limits" },
		{ 90, GRADE_CAUTION, "Life used 90%" },
		{ 99, GRADE_CAUTION, "Life used 99%" },
		{ 100, GRADE_BAD, "Life used 100%: rated endurance reached" },
		{ 255, GRADE_BAD, "Life used 255%: rated endurance reached" },
	};
	for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
		CHECK_CONTEXT("percentage used %u", cases[i].percent);
		synthetic(&dumps);
		with_devstat(&dumps);
		put_qword(dumps.devstat + 7 * 512 + 8, statistic(SUPPORTED_VALID, cases[i].percent));
		fixture_disk(&dumps, &disk);
		CHECK(disk.have_wear);
		CHECK_INT(disk.wear_percent, cases[i].percent);
		CHECK_INT(disk.grade, cases[i].grade);
		CHECK_STR(disk.grade_reason, cases[i].reason);
	}

	CHECK_CONTEXT("wear and a bad attribute: the worse wins, bad is not overwritten by caution");
	synthetic(&dumps);
	with_devstat(&dumps);
	put_qword(dumps.devstat + 7 * 512 + 8, statistic(SUPPORTED_VALID, 95));
	put_attribute(dumps.smart_data, 0, 0x01, 10, 10, 0);
	put_threshold(dumps.smart_thresholds, 0, 0x01, 10);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.grade, GRADE_BAD);
	CHECK_STR(disk.grade_reason, "Raw Read Error Rate at threshold (10 <= 10)");

	CHECK_CONTEXT("no page 7: B1, CA, E7, E9 in that order");
	static const uint8_t ids[] = { 0xB1, 0xCA, 0xE7, 0xE9 };
	for (size_t i = 0; i < sizeof ids; i++) {
		synthetic(&dumps);
		// Every candidate after this one is there too, and so is one with a value above 100 before it.
		int slot = 0;
		if (i > 0)
			put_attribute(dumps.smart_data, slot++, ids[i - 1], 200, 200, 0);
		for (size_t j = i; j < sizeof ids; j++)
			put_attribute(dumps.smart_data, slot++, ids[j], (uint8_t)(90 - j), 90, 0);
		fixture_disk(&dumps, &disk);
		CHECK_CONTEXT("fallback %02X", ids[i]);
		CHECK(disk.have_wear);
		CHECK_INT(disk.wear_source, SOURCE_ATTRIBUTE);
		CHECK_INT(disk.wear_attribute, ids[i]);
		CHECK_INT(disk.wear_percent, 10 + i);
	}
	CHECK_CONTEXT("fallback text and grade");
	synthetic(&dumps);
	put_attribute(dumps.smart_data, 0, 0xB1, 10, 10, 0);
	fixture_disk(&dumps, &disk);
	char text[64];
	disk_wear_text(&disk, text, sizeof text);
	CHECK_STR(text, "90%  (approx., attribute B1)");
	CHECK_INT(disk.grade, GRADE_CAUTION);
	CHECK_STR(disk.grade_reason, "Life used ~90% (attribute B1)");
	put_attribute(dumps.smart_data, 0, 0xB1, 0, 0, 0);
	fixture_disk(&dumps, &disk);
	CHECK_STR(disk.grade_reason, "Life used ~100% (attribute B1): rated endurance reached");

	CHECK_CONTEXT("an HDD's B1 is not wear");
	synthetic(&dumps);
	put_word(dumps.identify, 217, 5400);
	put_attribute(dumps.smart_data, 0, 0xB1, 10, 10, 0);
	fixture_disk(&dumps, &disk);
	CHECK(!disk.have_wear);

	CHECK_CONTEXT("page 7 wins over B1");
	synthetic(&dumps);
	with_devstat(&dumps);
	put_qword(dumps.devstat + 7 * 512 + 8, statistic(SUPPORTED_VALID, 4));
	put_attribute(dumps.smart_data, 0, 0xB1, 10, 10, 0);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.wear_source, SOURCE_DEVICE_STATISTICS);
	CHECK_INT(disk.wear_percent, 4);
	CHECK_CONTEXT("%s", "");
}

static void test_written(void)
{
	Dumps dumps;
	DiskInfo disk;
	char text[64];

	CHECK_CONTEXT("no page 1, Samsung: F1 x 512 B");
	synthetic(&dumps);
	put_string(dumps.identify, 27, 20, "Samsung SSD 860 EVO 250GB");
	put_attribute(dumps.smart_data, 0, 0xF1, 99, 99, 450052464);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.written_source, SOURCE_ATTRIBUTE);
	CHECK_INT(disk.written_bytes, 450052464ull * 512);
	disk_written_text(&disk, text, sizeof text);
	CHECK_STR(text, "230.4 GB  (approx., F1 x 512 B)");

	CHECK_CONTEXT("no page 1, not Samsung: F1's raw number");
	synthetic(&dumps);
	put_string(dumps.identify, 27, 20, "Crucial MX500");
	put_attribute(dumps.smart_data, 0, 0xF1, 99, 99, 12345);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.written_source, SOURCE_ATTRIBUTE_RAW);
	CHECK_INT(disk.written_raw, 12345);
	disk_written_text(&disk, text, sizeof text);
	CHECK_STR(text, "F1 raw 12345 (unit unknown)");

	CHECK_CONTEXT("page 1 wins over F1, in logical sectors");
	synthetic(&dumps);
	put_string(dumps.identify, 27, 20, "Samsung SSD");
	put_word(dumps.identify, 106, 0x5000);
	put_word(dumps.identify, 117, 2048);
	with_devstat(&dumps);
	put_qword(dumps.devstat + 512 + 24, statistic(SUPPORTED_VALID, 1000000000));
	put_attribute(dumps.smart_data, 0, 0xF1, 99, 99, 5);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.written_source, SOURCE_DEVICE_STATISTICS);
	CHECK_INT(disk.written_bytes, 4096000000000ull);
	disk_written_text(&disk, text, sizeof text);
	CHECK_STR(text, "4.10 TB  (Device Statistics)");

	CHECK_CONTEXT("nothing");
	synthetic(&dumps);
	fixture_disk(&dumps, &disk);
	CHECK_INT(disk.written_source, SOURCE_NONE);
	disk_written_text(&disk, text, sizeof text);
	CHECK_STR(text, "-");
	CHECK_CONTEXT("%s", "");
}

static void test_log_temperature(void)
{
	Dumps dumps;
	DiskInfo disk;

	CHECK_CONTEXT("no SMART temperature: the log's");
	synthetic(&dumps);
	with_devstat(&dumps);
	uint8_t *page5 = dumps.devstat + 5 * 512;
	put_qword(page5 + 8, statistic(SUPPORTED_VALID, 31));
	put_qword(page5 + 32, statistic(SUPPORTED_VALID, 44));
	put_qword(page5 + 40, statistic(SUPPORTED_VALID, 29));
	fixture_disk(&dumps, &disk);
	CHECK(disk.have_temperature && disk.temperature_from_log);
	CHECK_INT(disk.temperature, 31);
	CHECK(disk.have_temperature_range && disk.temperature_range_from_log);
	CHECK_INT(disk.temperature_min, 29);
	CHECK_INT(disk.temperature_max, 44);

	CHECK_CONTEXT("a log range that does not hold the current value");
	put_qword(page5 + 8, statistic(SUPPORTED_VALID, 50));
	fixture_disk(&dumps, &disk);
	CHECK(disk.have_temperature && !disk.have_temperature_range);

	CHECK_CONTEXT("lowest 0 is no range");
	put_qword(page5 + 8, statistic(SUPPORTED_VALID, 31));
	put_qword(page5 + 40, statistic(SUPPORTED_VALID, 0));
	fixture_disk(&dumps, &disk);
	CHECK(!disk.have_temperature_range);

	CHECK_CONTEXT("a SMART range is kept");
	synthetic(&dumps);
	with_devstat(&dumps);
	page5 = dumps.devstat + 5 * 512;
	put_qword(page5 + 8, statistic(SUPPORTED_VALID, 31));
	put_qword(page5 + 32, statistic(SUPPORTED_VALID, 60));
	put_qword(page5 + 40, statistic(SUPPORTED_VALID, 20));
	put_attribute(dumps.smart_data, 0, 0xC2, 60, 60, 0x0036001B002Bull);
	fixture_disk(&dumps, &disk);
	CHECK(!disk.temperature_from_log && !disk.temperature_range_from_log);
	CHECK_INT(disk.temperature_min, 27);

	CHECK_CONTEXT("power-on hours from the log without 09");
	synthetic(&dumps);
	with_devstat(&dumps);
	put_qword(dumps.devstat + 512 + 16, statistic(SUPPORTED_VALID, 77));
	fixture_disk(&dumps, &disk);
	uint32_t hours = 0;
	CHECK(disk_power_on_hours(&disk, &hours));
	CHECK_INT(hours, 77);
	CHECK_CONTEXT("%s", "");
}

// ---- Temperatures from the SMC ----

static void test_thermals(void)
{
	static const struct {
		int sensor;
		float celsius;
		Grade grade;
	} cases[] = {
		{ SENSOR_CPU, 79.9f, GRADE_GOOD },
		{ SENSOR_CPU, 80.0f, GRADE_CAUTION },
		{ SENSOR_GPU, 89.9f, GRADE_CAUTION },
		{ SENSOR_GPU, 90.0f, GRADE_BAD },
		{ SENSOR_EDRAM, 80.0f, GRADE_CAUTION },
		{ SENSOR_EDRAM, 90.0f, GRADE_BAD },
		{ SENSOR_BOARD, 59.9f, GRADE_GOOD },
		{ SENSOR_BOARD, 60.0f, GRADE_CAUTION },
		{ SENSOR_BOARD, 69.9f, GRADE_CAUTION },
		{ SENSOR_BOARD, 70.0f, GRADE_BAD },
		{ SENSOR_BOARD, 79.9f, GRADE_BAD },
	};
	for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
		CHECK_CONTEXT("%s at %.1f", sensor_name(cases[i].sensor), (double)cases[i].celsius);
		CHECK_INT(sensor_grade(cases[i].sensor, cases[i].celsius), cases[i].grade);
	}
	CHECK_CONTEXT("names");
	CHECK_STR(sensor_name(SENSOR_BOARD), "Board");
	CHECK_STR(sensor_name(-1), "?");
	CHECK_STR(sensor_name(SENSORS), "?");

	CHECK_CONTEXT("the SMC reply, from console A's log");
	Thermals thermals = { 0 };
	CHECK_INT(thermals_grade(&thermals), GRADE_UNKNOWN);
	const uint8_t reply[16] = { 0x07, 0x42, 0x44, 0x83, 0x40, 0xBF, 0x3D, 0x33, 0x2F, 0x29 };
	CHECK(thermals_add(&thermals, reply));
	CHECK(fabsf(thermals.now[SENSOR_CPU] - 68.26f) < 0.01f);
	CHECK(fabsf(thermals.now[SENSOR_GPU] - 64.51f) < 0.01f);
	CHECK(fabsf(thermals.now[SENSOR_EDRAM] - 61.75f) < 0.01f);
	CHECK(fabsf(thermals.now[SENSOR_BOARD] - 47.20f) < 0.01f);
	CHECK_INT(thermals_grade(&thermals), GRADE_GOOD);

	CHECK_CONTEXT("min, max and the history ring");
	uint8_t hot[16];
	smc_reply(hot, 85.0f, 50.0f, 50.0f, 40.0f);
	CHECK(thermals_add(&thermals, hot));
	CHECK_INT(thermals_grade(&thermals), GRADE_CAUTION);
	CHECK(thermals.max[SENSOR_CPU] == 85.0f);
	CHECK(fabsf(thermals.min[SENSOR_CPU] - 68.26f) < 0.01f);
	CHECK(thermals.min[SENSOR_GPU] == 50.0f);
	for (int i = 0; i < THERMAL_HISTORY; i++)
		CHECK(thermals_add(&thermals, hot));
	CHECK_INT(thermals.samples, 2 + THERMAL_HISTORY);
	CHECK(thermals.history[SENSOR_CPU][(thermals.samples - 1) % THERMAL_HISTORY] == 85.0f);

	CHECK_CONTEXT("not readings: zeros, above 150");
	const uint8_t zeros[16] = { 0x07 };
	CHECK(!thermals_add(&thermals, zeros));
	uint8_t too_hot[16];
	smc_reply(too_hot, 50.0f, 150.5f, 50.0f, 40.0f);
	CHECK(!thermals_add(&thermals, too_hot));
	CHECK_INT(thermals.failures, 2);
	CHECK_INT(thermals.samples, 2 + THERMAL_HISTORY);
	CHECK(thermals.now[SENSOR_GPU] == 50.0f);
	smc_reply(too_hot, 50.0f, 150.0f, 50.0f, 75.0f);
	CHECK(thermals_add(&thermals, too_hot));
	CHECK_INT(thermals_grade(&thermals), GRADE_BAD);
	CHECK_CONTEXT("%s", "");
}

// ---- Grades, names ----

static void test_grades(void)
{
	CHECK_CONTEXT("grade_worst");
	CHECK_INT(grade_worst(GRADE_UNKNOWN, GRADE_GOOD), GRADE_GOOD);
	CHECK_INT(grade_worst(GRADE_GOOD, GRADE_UNKNOWN), GRADE_GOOD);
	CHECK_INT(grade_worst(GRADE_CAUTION, GRADE_BAD), GRADE_BAD);
	CHECK_INT(grade_worst(GRADE_UNKNOWN, GRADE_UNKNOWN), GRADE_UNKNOWN);
	CHECK_STR(grade_name(GRADE_CAUTION), "CAUTION");
	CHECK_STR(grade_name((Grade)99), "UNKNOWN");
	CHECK_STR(tray_name(2), "closed");
	CHECK_STR(tray_name(7), "closed");
	CHECK_STR(av_pack_name(0x1F), "HDMI");
	CHECK_STR(av_pack_name(0x03), "Composite");
	CHECK_STR(av_pack_name(0x00), "unknown");
	CHECK_STR(board_name(0x00000223), "Xenon"); // console B
	CHECK_STR(board_name(0x10000000), "Zephyr");
	CHECK_STR(board_name(0x20000000), "Falcon");
	CHECK_STR(board_name(0x30000000), "Jasper");
	CHECK_STR(board_name(0x40000000), "Trinity");
	CHECK_STR(board_name(0x50000227), "Corona"); // console A
	CHECK_STR(board_name(0x6FFFFFFF), "Winchester");
	CHECK_STR(board_name(0x70000000), "unknown");
	CHECK_STR(board_name(0xFFFFFFFF), "unknown");
	CHECK_CONTEXT("%s", "");
}

static void test_masked_serial(void)
{
	char out[32];
	CHECK_CONTEXT("masked serial");
	report_masked_serial("", out, sizeof out);
	CHECK_STR(out, "");
	report_masked_serial("ABC", out, sizeof out);
	CHECK_STR(out, "ABC");
	report_masked_serial("ABCD", out, sizeof out);
	CHECK_STR(out, "ABCD");
	report_masked_serial("ABCDE", out, sizeof out);
	CHECK_STR(out, "*BCDE");
	report_masked_serial("S1234567890123456789", out, sizeof out);
	CHECK_STR(out, "****************6789");
	CHECK(strstr(out, "S123") == NULL);
	// A buffer too small: cut, never the serial's head.
	char small[8];
	report_masked_serial("S1234567890123456789", small, sizeof small);
	CHECK_STR(small, "*******");
	CHECK_CONTEXT("%s", "");
}

// ---- DVD drive ----

static void test_identify_packet(void)
{
	CHECK_CONTEXT("IDENTIFY PACKET");
	static uint8_t data[512];
	memset(data, 0, sizeof data);
	put_word(data, 0, 0x8580); // ATAPI, CD/DVD, removable
	put_string(data, 27, 20, "PLDS DVD-ROM DG-16D5S");
	put_string(data, 23, 4, "1532");
	put_string(data, 10, 10, "SERIALNUMBER12345678");
	DvdInfo dvd = { 0 };
	CHECK(dvd_read_identify_packet(&dvd, data));
	dvd.identified = true;
	CHECK_STR(dvd.model, "PLDS DVD-ROM DG-16D5S");
	CHECK_STR(dvd.firmware, "1532");
	CHECK_INT(dvd.device_type, DVD_DEVICE_TYPE_MMC);
	char shown[64];
	dvd_model_text(&dvd, shown, sizeof shown);
	CHECK_STR(shown, "Lite-On DG-16D5S");
	// The serial goes nowhere.
	CHECK(!strstr(dvd.model, "SERIAL") && !strstr(dvd.firmware, "SERIAL"));

	// Console A's drive, as it answered (run 19): four spaces inside the model.
	put_string(data, 27, 20, "PLDS    DG-16D5S");
	put_string(data, 23, 4, "1175");
	CHECK(dvd_read_identify_packet(&dvd, data));
	CHECK_STR(dvd.model, "PLDS    DG-16D5S");
	dvd_model_text(&dvd, shown, sizeof shown);
	CHECK_STR(shown, "Lite-On DG-16D5S");

	// Every drive the app names, by its model string: vendor (8) and product (16) as the kernel's drive table and
	// flashing-tool logs give them, and looser spellings.
	static const struct {
		const char *model, *shown;
	} drives[] = {
		{ "TSSTcorpDVD-ROM TS-H943A", "Toshiba-Samsung TS-H943" },
		{ "TSSTcorp DVD-ROM TS-H943A", "Toshiba-Samsung TS-H943" },
		{ "HL-DT-STDVD-ROM GDR3120L", "Hitachi-LG GDR-3120L" },
		{ "HL-DT-ST DVD-ROM GDR3120L", "Hitachi-LG GDR-3120L" },
		{ "PBDS    VAD6038-64930C", "BenQ VAD6038" },
		{ "PBDS VAD6038", "BenQ VAD6038" },
		{ "SATA    DVD-ROM", "BenQ VAD6038" },
		{ "PLDS    DG-16D2S", "Lite-On DG-16D2S" },
		{ "PLDS    DG-16D4S", "Lite-On DG-16D4S" },
		{ "PLDS    DG-16D5S", "Lite-On DG-16D5S" },
		{ "PLDS DG-16D4S", "Lite-On DG-16D4S" },
		{ "HL-DT-STDVD-ROM DL10N", "Hitachi-LG DL10N" },
		{ "HL-DT-ST DVD-ROM DL10N", "Hitachi-LG DL10N" },
		// A generic name that only looks like the first BenQ's stays as it is.
		{ "SATA DVD-ROM", "SATA DVD-ROM" },
		{ "Optiarc DVD-ROM", "Optiarc DVD-ROM" },
	};
	for (unsigned i = 0; i < sizeof drives / sizeof *drives; i++) {
		put_string(data, 27, 20, drives[i].model);
		CHECK(dvd_read_identify_packet(&dvd, data));
		dvd_model_text(&dvd, shown, sizeof shown);
		CHECK_STR(shown, drives[i].shown);
	}

	// An unknown drive shows its model as it gave it.
	put_string(data, 27, 20, "ACME DVD-9000");
	CHECK(dvd_read_identify_packet(&dvd, data));
	dvd_model_text(&dvd, shown, sizeof shown);
	CHECK_STR(shown, "ACME DVD-9000");

	// Not ATAPI (an ATA device's word 0), no model, or an unprintable model: no answer.
	put_word(data, 0, 0x0040);
	CHECK(!dvd_read_identify_packet(&dvd, data));
	put_word(data, 0, 0x8580);
	put_string(data, 27, 20, "");
	CHECK(!dvd_read_identify_packet(&dvd, data));
	put_string(data, 27, 20, "DVD");
	data[27 * 2 + 1] = 0x01;
	CHECK(!dvd_read_identify_packet(&dvd, data));
	dvd.identified = false;
	dvd_model_text(&dvd, shown, sizeof shown);
	CHECK_STR(shown, "-");
	CHECK_CONTEXT("%s", "");
}

// Console A's drive as it answered (tests/fixtures/dvd-dg16d5s, serial zeroed), and the hard drives' IDENTIFY blocks,
// which must never pass for a DVD drive's.
static void test_dvd_fixture(void)
{
	CHECK_CONTEXT("DVD fixture");
	static uint8_t identify[512];
	CHECK_INT(hex_load(FIXTURES_DIR "/dvd-dg16d5s/identify_packet.hex", identify, sizeof identify), 512);
	CHECK_INT(ata_word(identify, 0), 0x85C0); // ATAPI, CD/DVD, removable, DRQ within 50 us
	DvdInfo dvd = { 0 };
	CHECK(dvd_read_identify_packet(&dvd, identify));
	CHECK_STR(dvd.model, "PLDS    DG-16D5S");
	CHECK_STR(dvd.firmware, "1175");
	CHECK_INT(dvd.device_type, DVD_DEVICE_TYPE_MMC);
	CHECK(!dvd.identified && !dvd.path && !dvd.error[0]); // the parser fills in only what the drive said
	dvd.identified = true;
	char shown[64];
	dvd_model_text(&dvd, shown, sizeof shown);
	CHECK_STR(shown, "Lite-On DG-16D5S");
	// A short buffer gets a cut, terminated name.
	char small[8];
	dvd_model_text(&dvd, small, sizeof small);
	CHECK_STR(small, "Lite-On");

	static const char *const hard_drives[] = { "hdd-st500lm012", "ssd-870evo" };
	for (unsigned i = 0; i < sizeof hard_drives / sizeof *hard_drives; i++) {
		Dumps dumps;
		fixture_load(hard_drives[i], &dumps);
		DvdInfo none = { 0 };
		CHECK(!dvd_read_identify_packet(&none, dumps.identify));
		CHECK(!none.model[0] && !none.firmware[0] && !none.device_type);
	}
}

// Word 0 as ATA8-ACS gives it for IDENTIFY PACKET DEVICE: bits 15:14 10b (ATAPI), 12:8 the device type.
static void test_identify_packet_word0(void)
{
	CHECK_CONTEXT("IDENTIFY PACKET word 0");
	static uint8_t data[512];
	memset(data, 0, sizeof data);
	put_string(data, 27, 20, "PLDS    DG-16D5S");
	DvdInfo dvd = { 0 };
	static const struct {
		uint16_t word0;
		bool atapi;
		uint8_t type;
	} cases[] = {
		{ 0x85C0, true, 0x05 }, // console A
		{ 0x8580, true, 0x05 },
		{ 0x8000, true, 0x00 }, // a direct-access ATAPI device still answers; the type tells
		{ 0x9F00, true, 0x1F },
		{ 0x0040, false, 0 }, // ATA (hard drive)
		{ 0x0000, false, 0 }, // nothing (an all-zero buffer)
		{ 0x4000, false, 0 }, // bits 15:14 01b, reserved
		{ 0xC580, false, 0 }, // bits 15:14 11b, reserved
		{ 0xFFFF, false, 0 }, // a floating bus
	};
	for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
		CHECK_CONTEXT("IDENTIFY PACKET word 0 %04X", cases[i].word0);
		put_word(data, 0, cases[i].word0);
		memset(&dvd, 0, sizeof dvd);
		CHECK(dvd_read_identify_packet(&dvd, data) == cases[i].atapi);
		CHECK_INT(dvd.device_type, cases[i].type);
	}

	// No firmware revision is not a reason to drop the model.
	CHECK_CONTEXT("IDENTIFY PACKET empty firmware");
	put_word(data, 0, 0x85C0);
	put_string(data, 23, 4, "");
	memset(&dvd, 0, sizeof dvd);
	CHECK(dvd_read_identify_packet(&dvd, data));
	CHECK_STR(dvd.firmware, "");
	// Firmware at its longest, eight characters.
	put_string(data, 23, 4, "ABCDEFGH");
	CHECK(dvd_read_identify_packet(&dvd, data));
	CHECK_STR(dvd.firmware, "ABCDEFGH");
	CHECK_CONTEXT("%s", "");
}

// The boot flash: the header's offsets, a CB header, where the CB_B is, and DashLaunch's names for the CB builds.
static void test_flash(void)
{
	CHECK_CONTEXT("flash header");
	uint8_t header[FLASH_HEADER_BYTES] = { 0xFF, 0x4F, 0x07, 0x60, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00 };
	memcpy(header + 0x10, "© 2004-2011 Microsoft Corporation. All rights reserved.", 56);
	header[0x62] = 0x40; // keyvault 0x4000 bytes
	header[0x6E] = 0x40; // at 0x4000
	header[0x7A] = 0x30; // SMC 0x3000 bytes
	header[0x7E] = 0x10; // at 0x1000
	FlashLayout layout;
	CHECK(flash_parse_header(header, &layout));
	CHECK_INT(layout.cb_offset, 0x8000);
	CHECK_INT(layout.kv_offset, 0x4000);
	CHECK_INT(layout.kv_bytes, 0x4000);
	CHECK_INT(layout.smc_offset, 0x1000);
	CHECK_INT(layout.smc_bytes, 0x3000);
	CHECK_INT(layout.cbb_offset, 0);
	header[1] = 0x4E;
	CHECK(!flash_parse_header(header, &layout));
	header[1] = 0x4F;
	header[10] = 0x00; // CB at 0: inside the header
	CHECK(!flash_parse_header(header, &layout));

	CHECK_CONTEXT("CB header");
	// "CB", build 13121, QFE 0, flags 0800h (a CB_B follows), entry 3C0h, size 1D1Ah.
	static const uint8_t cba[16] = { 0x43, 0x42, 0x33, 0x41, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x03, 0xC0, 0x00,
		0x00, 0x1D, 0x1A };
	FlashBootloader cb;
	CHECK(flash_parse_bootloader(cba, &cb));
	CHECK_INT(cb.build, 13121);
	CHECK_INT(cb.flags, 0x0800);
	CHECK_INT(cb.size, 0x1D1A);
	layout = (FlashLayout){ .cb_offset = 0x8000 };
	flash_note_cb(&layout, &cb);
	CHECK_INT(layout.cbb_offset, 0x8000 + 0x1D20);
	cb.flags = 0;
	flash_note_cb(&layout, &cb);
	CHECK_INT(layout.cbb_offset, 0);
	// "SB" passes the same mask as DashLaunch's; anything else, an erased page above all, does not.
	uint8_t other[16];
	memcpy(other, cba, sizeof other);
	other[0] = 0x53;
	CHECK(flash_parse_bootloader(other, &cb));
	memset(other, 0xFF, sizeof other);
	CHECK(!flash_parse_bootloader(other, &cb));
	memcpy(other, cba, sizeof other);
	other[12] = 0x10; // size 0x10001D1A: no CB is that big
	CHECK(!flash_parse_bootloader(other, &cb));

	CHECK_CONTEXT("boot type");
	CHECK_INT(flash_boot_type(1921, 0, 0), BOOT_JTAG);
	CHECK_INT(flash_boot_type(6723, 0, 0), BOOT_JTAG);
	CHECK_INT(flash_boot_type(6752, 0, 0), BOOT_GLITCH2);
	CHECK_INT(flash_boot_type(13121, 0x0800, 0), BOOT_GLITCH2);
	CHECK_INT(flash_boot_type(9188, 0x0800, 0), BOOT_GLITCH2);
	CHECK_INT(flash_boot_type(9188, 0x0801, 0), BOOT_GLITCH2M);
	CHECK_INT(flash_boot_type(14352, 0, 0), BOOT_GLITCH2M);
	CHECK_INT(flash_boot_type(6750, 0, 0), BOOT_GLITCH); // a stock Jasper CB: fat RGH1
	CHECK_INT(flash_boot_type(1940, 0, 0), BOOT_GLITCH);
	CHECK_INT(flash_boot_type(13182, 0, 0), BOOT_UNKNOWN); // a slim build DashLaunch doesn't list
	CHECK_INT(flash_boot_type(0, 0, 0), BOOT_UNKNOWN);
	// RGH3 by its CB_B whatever the CB_A, as console A's image (run 20): CB_A 10918 flags 0801h, CB_B 15432.
	CHECK_INT(flash_boot_type(10918, 0x0801, 15432), BOOT_RGH3);
	CHECK_INT(flash_boot_type(10918, 0x0801, 0), BOOT_UNKNOWN);
	CHECK_INT(flash_boot_type(13121, 0x0800, 13182), BOOT_GLITCH2);
	CHECK_STR(boot_type_name(BOOT_RGH3), "RGH3");
	CHECK_STR(boot_type_name(BOOT_GLITCH2), "Glitch2 (RGH1.2/2)");
	CHECK_STR(flash_cb_board(13121), "Corona");
	CHECK_STR(flash_cb_board(7378), "Xenon");
	CHECK_STR(flash_cb_board(9188), "Trinity");
	CHECK_STR(flash_cb_board(20000), "unknown");
	CHECK_STR(flash_storage_name(0x50000227), "NAND");
	CHECK_STR(flash_storage_name(0x50020227), "eMMC");
	CHECK_CONTEXT("%s", "");
}

int main(void)
{
	test_hdd_fixture();
	test_ssd_fixture();
	test_identify();
	test_smart_status();
	test_smart_table();
	test_thresholds();
	test_sector_counters();
	test_temperatures();
	test_devstat();
	test_wear();
	test_written();
	test_log_temperature();
	test_thermals();
	test_grades();
	test_masked_serial();
	test_identify_packet();
	test_identify_packet_word0();
	test_dvd_fixture();
	test_flash();
	return check_done("parse");
}
