// The console's side of the probe's pure code, faked on a PC: the log, the text renderer, hlog's state, and the
// fixtures. See host.h.
#include "host.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ata_parse.h"
#include "check.h"
#include "hlog.h"
#include "xsdk/log.h"
#include "xsdk/text.h"

// A fixed version: the golden reports must not change with every release.
const char app_version[] = "0.0.0-test";

int hlog_level = HLOG_OFF;
char host_last_run_step[64];

int check_failures;
int check_count;
char check_context[768];

int check_done(const char *test)
{
	if (check_failures)
		fprintf(stderr, "%s: %d of %d checks FAILED\n", test, check_failures, check_count);
	else
		printf("%s: all %d checks passed\n", test, check_count);
	return check_failures ? 1 : 0;
}

// ---- hlog.c's functions the pure code calls ----

const char *hlog_last_run_step(void)
{
	return host_last_run_step;
}

void hlog_hex(const void *data, size_t length)
{
	(void)data;
	(void)length;
}

void hlog_step(const char *format, ...)
{
	(void)format;
}

// ---- The log ----

static char log_buffer[1 << 16];
static size_t log_used;

void xsdk_log_write(const char *format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof line, format, args);
	va_end(args);
	const int n = snprintf(log_buffer + log_used, sizeof log_buffer - log_used, "%s\n", line);
	if (n > 0 && (size_t)n < sizeof log_buffer - log_used)
		log_used += (size_t)n;
}

const char *log_text(void)
{
	return log_buffer;
}

void log_clear(void)
{
	log_used = 0;
	log_buffer[0] = 0;
}

bool log_has_line(const char *line)
{
	const size_t length = strlen(line);
	for (const char *at = log_buffer; (at = strstr(at, line)) != NULL; at++)
		if ((at == log_buffer || at[-1] == '\n') && at[length] == '\n')
			return true;
	return false;
}

// ---- The screen ----

Draw draws[MAX_DRAWS];
int draw_count;

void draws_clear(void)
{
	draw_count = 0;
}

int utf8_cells(const char *utf8)
{
	int cells = 0;
	for (const unsigned char *s = (const unsigned char *)utf8; *s; s++)
		if ((*s & 0xC0) != 0x80 && *s >= 0x20 && *s != 0x7F)
			cells++;
	return cells;
}

void xsdk_text_draw(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *utf8)
{
	if (draw_count == MAX_DRAWS) {
		fprintf(stderr, "more than %d draws in a frame\n", MAX_DRAWS);
		abort();
	}
	Draw *draw = &draws[draw_count++];
	draw->x = x;
	draw->y = y;
	draw->scale = scale;
	draw->argb = argb;
	snprintf(draw->text, sizeof draw->text, "%s", utf8);
	draw->cells = utf8_cells(utf8);
	draw->newline = strchr(utf8, '\n') != NULL;
}

void xsdk_text_measure(const char *utf8, uint32_t scale, uint32_t *width, uint32_t *height)
{
	uint32_t longest = 0, cells = 0, lines = 1;
	for (const unsigned char *s = (const unsigned char *)utf8; *s; s++) {
		if (*s == '\n') {
			lines++;
			cells = 0;
		} else if ((*s & 0xC0) != 0x80 && *s >= 0x20 && *s != 0x7F && ++cells > longest) {
			longest = cells;
		}
	}
	*width = longest * XSDK_TEXT_CELL_WIDTH * scale;
	*height = lines * XSDK_TEXT_CELL_HEIGHT * scale;
}

// ---- Fixtures ----

long hex_load(const char *path, uint8_t *out, size_t out_bytes)
{
	FILE *file = fopen(path, "r");
	if (!file)
		return -1;
	char line[256];
	size_t n = 0;
	while (fgets(line, sizeof line, file)) {
		if (line[0] == '#')
			continue;
		const char *at = strchr(line, ':');
		if (!at)
			continue;
		at++;
		for (;;) {
			char *end;
			const unsigned long byte = strtoul(at, &end, 16);
			if (end == at)
				break;
			if (n == out_bytes || byte > 0xFF) {
				fclose(file);
				return -1;
			}
			out[n++] = (uint8_t)byte;
			at = end;
		}
	}
	fclose(file);
	return (long)n;
}

static void load_exact(const char *name, const char *file, uint8_t *out, size_t bytes)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s/%s", FIXTURES_DIR, name, file);
	if (hex_load(path, out, bytes) != (long)bytes) {
		fprintf(stderr, "fixture %s: not %zu bytes of hex\n", path, bytes);
		exit(2);
	}
}

void fixture_load(const char *name, Dumps *dumps)
{
	memset(dumps, 0, sizeof *dumps);
	load_exact(name, "identify.hex", dumps->identify, 512);
	load_exact(name, "smart_data.hex", dumps->smart_data, 512);
	load_exact(name, "smart_thresholds.hex", dumps->smart_thresholds, 512);
	load_exact(name, "log_directory.hex", dumps->log_directory, 512);
	load_exact(name, "smart_status.hex", dumps->status, 2);
	char path[512];
	snprintf(path, sizeof path, "%s/%s/devstat.hex", FIXTURES_DIR, name);
	const long bytes = hex_load(path, dumps->devstat, sizeof dumps->devstat);
	dumps->devstat_bytes = bytes > 0 ? (size_t)bytes : 0;
	dumps->have_smart = dumps->have_thresholds = true;
}

// read_device_statistics in disk.c, with the dumps for the drive's answers.
static void read_devstat(const Dumps *dumps, DeviceStatistics *stats)
{
	if (!devstat_read_directory(stats, dumps->log_directory))
		return;
	if (dumps->devstat_bytes < SECTOR_BYTES) {
		snprintf(stats->note, sizeof stats->note, "Device Statistics page 0 not readable");
		return;
	}
	if (!devstat_read_page_list(stats, dumps->devstat))
		return;
	const uint8_t count = devstat_pages_wanted(stats);
	if (count < 2)
		return;
	if (!ata_request_allowed(ATA_SMART, SMART_READ_LOG, LOG_DEVICE_STATISTICS, count)) {
		fprintf(stderr, "devstat_pages_wanted asked for %u pages, which ata_send would refuse\n", count);
		abort();
	}
	if (dumps->devstat_bytes < (size_t)count * SECTOR_BYTES) {
		snprintf(stats->note, sizeof stats->note, "Device Statistics pages 0-%u not readable", count - 1u);
		return;
	}
	devstat_read_pages(stats, dumps->devstat, count);
}

void fixture_disk(const Dumps *dumps, DiskInfo *disk)
{
	memset(disk, 0, sizeof *disk);
	if (!ata_looks_like_identify(dumps->identify)) {
		snprintf(disk->error, sizeof disk->error, "IDENTIFY [handle]: data is not IDENTIFY");
		disk_grade(disk);
		return;
	}
	disk->identified = true;
	disk->path = "handle";
	ata_read_identify(disk, dumps->identify);
	disk->smart_status = ata_smart_status(dumps->status[0], dumps->status[1]);
	disk->have_smart = dumps->have_smart;
	disk->have_thresholds = dumps->have_thresholds;
	if (disk->have_smart)
		ata_read_smart(disk, dumps->smart_data, disk->have_thresholds ? dumps->smart_thresholds : NULL);
	if (disk->smart_enabled)
		read_devstat(dumps, &disk->devstat);
	disk_derive_health(disk);
	disk_grade(disk);
}

void smc_reply(uint8_t reply[16], float cpu, float gpu, float edram, float board)
{
	const float celsius[SENSORS] = { cpu, gpu, edram, board };
	memset(reply, 0, 16);
	reply[0] = 0x07;
	for (int s = 0; s < SENSORS; s++) {
		const unsigned value = (unsigned)(celsius[s] * 256.0f + 0.5f);
		reply[2 * s + 1] = (uint8_t)value;
		reply[2 * s + 2] = (uint8_t)(value >> 8);
	}
}
