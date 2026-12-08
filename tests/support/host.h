// host.h: what the probe's code needs from the console, faked on a PC, and the fixtures.
#ifndef TESTS_HOST_H
#define TESTS_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "health.h"

// ---- The log (xsdk_log_write) ----

// Every line logged since log_clear(), '\n'-separated; logged at all only while hlog_level is above HLOG_OFF.
const char *log_text(void);
void log_clear(void);
// Whether some logged line is exactly line.
bool log_has_line(const char *line);

// ---- The screen (xsdk_text_draw) ----

enum { DRAW_TEXT_BYTES = 1024, MAX_DRAWS = 1024 };

typedef struct {
	int32_t x, y;
	uint32_t scale, argb;
	char text[DRAW_TEXT_BYTES];
	int cells; // code points drawn, control characters aside: each is one glyph in xsdk's ring
	bool newline; // the text holds '\n' (ui.c draws single lines)
} Draw;

extern Draw draws[MAX_DRAWS];
extern int draw_count;
void draws_clear(void);
// Code points of utf8 that xsdk draws as a cell.
int utf8_cells(const char *utf8);

// The hang trail's last step, as hlog_last_run_step() returns it ("" by default).
extern char host_last_run_step[64];

// ---- Fixtures (tests/fixtures, from tools/extract_fixtures.py) ----

typedef struct {
	uint8_t identify[512], smart_data[512], smart_thresholds[512], log_directory[512];
	uint8_t devstat[4096];
	size_t devstat_bytes; // 0: the drive has no Device Statistics dump
	uint8_t status[2]; // SMART RETURN STATUS: cylinder low, high
	bool have_smart, have_thresholds; // false: that command failed
} Dumps;

// Reads a .hex file (the log's "0000: XX XX ..." lines, '#' comments) into out; the bytes read, or -1.
long hex_load(const char *path, uint8_t *out, size_t out_bytes);
// Loads tests/fixtures/name; aborts if a file is missing.
void fixture_load(const char *name, Dumps *dumps);
// What disk.c's read_ata and disk_read make of these dumps, in the same order: IDENTIFY, RETURN STATUS, SMART data
// and thresholds, the Device Statistics log, the derived values, the grade.
void fixture_disk(const Dumps *dumps, DiskInfo *disk);

// The SMC 0x07 reply as 4 temperatures, 8.8 fixed point.
void smc_reply(uint8_t reply[16], float cpu, float gpu, float edram, float board);

#endif
