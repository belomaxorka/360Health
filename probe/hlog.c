#include "hlog.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
	// Every step is written at this width, so a shorter one overwrites a longer one whole.
	STEP_BYTES = 64,
	IDENTIFY_BYTES = 512,
};

static const char TRAIL[] = "360Health.step";

int hlog_level = HLOG_OFF;

static FILE *trail;
static char last_run_step[STEP_BYTES];

static void read_last_trail(void)
{
	// stat first: xsdk's fopen logs every file it can't open, and no trail is the normal case.
	struct stat ignored;
	if (stat(TRAIL, &ignored) != 0)
		return;
	FILE *const file = fopen(TRAIL, "r");
	if (!file)
		return;
	if (!fgets(last_run_step, sizeof last_run_step, file))
		last_run_step[0] = 0;
	fclose(file);
	size_t length = strlen(last_run_step);
	while (length > 0 && (last_run_step[length - 1] == '\n' || last_run_step[length - 1] == ' '))
		last_run_step[--length] = 0;
	// A trail cut off before its first step still says the run never ended.
	if (!last_run_step[0])
		snprintf(last_run_step, sizeof last_run_step, "start");
	HLOG_E("hlog: the last run did not exit normally; it stopped at: %s", last_run_step);
}

void hlog_open(void)
{
#ifdef HEALTH_DEBUG_LOG
	hlog_level = HLOG_DUMP;
	HLOG_I("hlog: debug build: logging everything, dumps included");
#else
	struct stat ignored;
	if (stat("debug.txt", &ignored) == 0) {
		hlog_level = HLOG_INFO;
		HLOG_I("hlog: debug.txt found: logging errors, steps and readings, no dumps");
	} else {
		// xsdk opened its log before main; without debug.txt nothing is kept.
		char path[256] = "";
		const char *const opened = xsdk_log_path();
		if (opened)
			snprintf(path, sizeof path, "%s", opened);
		xsdk_log_close();
		if (path[0])
			(void)unlink(path);
	}
#endif
	read_last_trail();
	trail = fopen(TRAIL, "w");
	if (!trail)
		HLOG_E("hlog: could not create %s: no hang trail this run", TRAIL);
}

void hlog_hex(const void *data, size_t length)
{
	if (!hlog_dumps())
		return;
	const unsigned char *bytes = data;
	for (size_t offset = 0; offset < length; offset += 16) {
		char line[16 * 3 + 16 + 16];
		int n = snprintf(line, sizeof line, "  %04X:", (unsigned)offset);
		for (size_t i = 0; i < 16 && offset + i < length; i++)
			n += snprintf(line + n, sizeof line - (size_t)n, " %02X", bytes[offset + i]);
		xsdk_log_write("%s", line);
	}
}

void hlog_hex_identify(const void *identify)
{
	if (!hlog_dumps())
		return;
	static uint8_t copy[IDENTIFY_BYTES];
	memcpy(copy, identify, sizeof copy);
#ifndef HLOG_UNREDACTED
	memset(copy + 10 * 2, '*', 10 * 2); // serial number, words 10-19
	memset(copy + 108 * 2, '*', 4 * 2); // World Wide Name, words 108-111
	xsdk_log_write("  (serial, words 10-19, and WWN, words 108-111, blanked to 2A)");
#endif
	hlog_hex(copy, sizeof copy);
}

void hlog_step(const char *format, ...)
{
	char step[STEP_BYTES];
	va_list args;
	va_start(args, format);
	vsnprintf(step, sizeof step, format, args);
	va_end(args);
	HLOG_T("step: %s", step);
	if (!trail)
		return;
	rewind(trail);
	fprintf(trail, "%-*s\n", STEP_BYTES - 2, step);
	fflush(trail);
}

const char *hlog_last_run_step(void)
{
	return last_run_step;
}

void hlog_close(void)
{
	if (!trail)
		return;
	fclose(trail);
	trail = NULL;
	if (remove(TRAIL) != 0)
		HLOG_E("hlog: could not delete %s", TRAIL);
}
