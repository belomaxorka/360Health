// report.h: the log, plus a short summary that main.c shows on screen.
#ifndef PROBE_REPORT_H
#define PROBE_REPORT_H

#include <stddef.h>

enum { REPORT_MAX_LINES = 28, REPORT_LINE_BYTES = 120 };

// Writes a line to the log and keeps it for the screen.
void report(const char *format, ...) __attribute__((format(printf, 1, 2)));
// Writes len bytes as a hex dump to the log only.
void report_hex(const void *data, size_t length);
// The summary, as one string of '\n'-separated lines.
const char *report_text(void);

// The probe's stages, in the order main.c runs them.
void probe_system(void);
void probe_smc(void);
void probe_disk(void);
void probe_devices(void);

#endif
