// hlog: 360Health's diagnostic log and hang trail (docs/logging-design.md).
//
// The log is xsdk's 360Health.log, written line by line. A release build keeps it only when debug.txt sits beside
// the .xex, and then without data dumps; a debug build (CMake -DHEALTH_DEBUG_LOG=ON) always keeps it, dumps included.
// Lines above the build's ceiling compile to nothing.
//
// The hang trail, 360Health.step beside the .xex, names the step being run and is deleted when the app exits
// normally: if the next launch finds it, the last run hung or crashed there. It holds step names only, never data.
#ifndef PROBE_HLOG_H
#define PROBE_HLOG_H

#include <stdbool.h>
#include <stddef.h>

#include "xsdk/log.h"

enum {
	HLOG_OFF,
	HLOG_ERROR, // a call failed
	HLOG_TRACE, // which step runs and how each kernel, ATA or SMC call returned
	HLOG_INFO, // what was read, parsed: versions, model, SMART table, temperatures
	HLOG_DUMP, // raw buffers in hex and export addresses; debug builds only
};

#ifdef HEALTH_DEBUG_LOG
#define HLOG_MAX_LEVEL HLOG_DUMP
#else
#define HLOG_MAX_LEVEL HLOG_INFO
#endif

// The level this run logs at: HLOG_OFF unless debug.txt (release) or a debug build turned the log on.
extern int hlog_level;

#define HLOG_AT(level, ...) \
	do { \
		if ((level) <= HLOG_MAX_LEVEL && (level) <= hlog_level) \
			xsdk_log_write(__VA_ARGS__); \
	} while (0)
#define HLOG_E(...) HLOG_AT(HLOG_ERROR, __VA_ARGS__)
#define HLOG_T(...) HLOG_AT(HLOG_TRACE, __VA_ARGS__)
#define HLOG_I(...) HLOG_AT(HLOG_INFO, __VA_ARGS__)
#define HLOG_D(...) HLOG_AT(HLOG_DUMP, __VA_ARGS__)

// First thing in main: decides the level, and closes and deletes xsdk's log file when the log is off. Also reads the
// hang trail the last run left, if any, and starts this run's.
void hlog_open(void);

// Whether this run logs dumps; lets callers skip building a buffer to dump.
static inline bool hlog_dumps(void)
{
	return HLOG_DUMP <= HLOG_MAX_LEVEL && HLOG_DUMP <= hlog_level;
}

// Writes length bytes as a hex dump at HLOG_DUMP.
void hlog_hex(const void *data, size_t length);

// Writes a 512-byte IDENTIFY block as a hex dump at HLOG_DUMP, with the serial (words 10-19) and the World Wide Name
// (words 108-111) blanked to '*' bytes, as smartctl -q noserial does. -DHLOG_UNREDACTED keeps them, for research.
void hlog_hex_identify(const void *identify);

// Names the step about to run, in the hang trail and as a trace line; printf-style, cut to the trail's width.
void hlog_step(const char *format, ...) __attribute__((format(printf, 1, 2)));

// The step the last run stopped at, or "" if it ended normally or left no trail.
const char *hlog_last_run_step(void);

// On a normal exit: deletes the hang trail.
void hlog_close(void);

#endif
