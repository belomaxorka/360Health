#include "report.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "xsdk/log.h"

static char text[REPORT_MAX_LINES * REPORT_LINE_BYTES];
static size_t used;
static unsigned lines;

void report(const char *format, ...)
{
	char line[REPORT_LINE_BYTES];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof line, format, args);
	va_end(args);
	xsdk_log_write("%s", line);
	if (lines >= REPORT_MAX_LINES)
		return;
	const int written = snprintf(text + used, sizeof text - used, "%s\n", line);
	if (written > 0 && (size_t)written < sizeof text - used) {
		used += (size_t)written;
		lines++;
	}
}

void report_hex(const void *data, size_t length)
{
	const unsigned char *bytes = data;
	for (size_t offset = 0; offset < length; offset += 16) {
		char line[16 * 3 + 16 + 16];
		int n = snprintf(line, sizeof line, "  %04X:", (unsigned)offset);
		for (size_t i = 0; i < 16 && offset + i < length; i++)
			n += snprintf(line + n, sizeof line - (size_t)n, " %02X", bytes[offset + i]);
		xsdk_log_write("%s", line);
	}
}

const char *report_text(void)
{
	return text;
}
