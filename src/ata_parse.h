// ata_parse.h: the hard drive code that needs no kernel: the read-only command list, and parsing and grading what
// the drive returns. disk.c does the I/O and calls these; tests/ builds this file on a PC.
#ifndef HEALTH_ATA_PARSE_H
#define HEALTH_ATA_PARSE_H

#include <stdbool.h>
#include <stdint.h>

#include "health.h"

enum {
	ATA_IDENTIFY = 0xEC,
	ATA_SMART = 0xB0,
	SMART_READ_DATA = 0xD0,
	SMART_READ_THRESHOLDS = 0xD1,
	SMART_RETURN_STATUS = 0xDA,
	SMART_READ_LOG = 0xD5,
	LOG_DIRECTORY = 0x00,
	LOG_DEVICE_STATISTICS = 0x04,
	SECTOR_BYTES = 512,
	// The physical buffer is 4 KB: eight log pages.
	BUFFER_BYTES = 4096,
	MAX_LOG_PAGES = BUFFER_BYTES / SECTOR_BYTES,
};

// The only commands this program ever sends to the drive. SMART READ LOG only for the log directory and the Device
// Statistics log, both read-only (ACS-3 table A.2).
bool ata_allowed(uint8_t command, uint8_t feature, uint8_t log_address);
// ata_allowed, and 1 to MAX_LOG_PAGES pages: what disk.c's ata_send checks before every command.
bool ata_request_allowed(uint8_t command, uint8_t feature, uint8_t log_address, uint8_t pages);

// Word index of ATA data: little-endian 16-bit words, read byte by byte for the big-endian CPU.
uint16_t ata_word(const uint8_t *data, int index);
// An ATA string (the two bytes of each word swapped), trimmed, unprintable bytes as '?'; out holds words * 2 + 1.
void ata_string(const uint8_t *data, int first_word, int words, char *out);
// Whether a 512-byte block is IDENTIFY data: a model string, all printable.
bool ata_looks_like_identify(const uint8_t *identify);
// Model, serial, firmware, capacity, SMART support, drive type and sector size from IDENTIFY.
void ata_read_identify(DiskInfo *info, const uint8_t *identify);
// SMART RETURN STATUS: the cylinder registers after the command, 4F/C2 passed, F4/2C threshold exceeded.
SmartStatus ata_smart_status(uint8_t cyl_low, uint8_t cyl_high);
// The attribute table from SMART READ DATA, with thresholds (or NULL) and each attribute's grade; the temperature.
void ata_read_smart(DiskInfo *info, const uint8_t *data, const uint8_t *thresholds);

// ---- Device Statistics (ACS-3 r5 annex A.5), in the order disk.c reads it ----

// The SMART log directory: the Device Statistics log's page count; false (and a note) if it has none.
bool devstat_read_directory(DeviceStatistics *stats, const uint8_t *directory);
// Page 0: the list of supported pages; false (and a note) if the page is empty.
bool devstat_read_page_list(DeviceStatistics *stats, const uint8_t *page0);
// How many pages to read from page 0 to reach the highest of pages 1, 5 and 7 listed, within the log's size; 0 if
// none is listed.
uint8_t devstat_pages_wanted(const DeviceStatistics *stats);
// Pages 1, 5 and 7 out of count pages read from page 0.
void devstat_read_pages(DeviceStatistics *stats, const uint8_t *pages, uint8_t count);

// Life used, data written and the temperature, from the Device Statistics log first, else from SMART attributes.
void disk_derive_health(DiskInfo *info);
// The drive's grade and its reason, as CrystalDiskInfo judges it, with an SSD's life used.
void disk_grade(DiskInfo *info);

#endif
