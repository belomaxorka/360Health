// Read-only SMC queries (free60.org/Hardware/Console/SMC, landaire/LaunchCode smc.cpp).
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "health.h"
#include "kx.h"
#include "hlog.h"

// Queries only. 0x8x and 0x9x set power, LEDs, fans and the tray, and are never sent.
static const uint8_t READ_COMMANDS[] = { 0x01, 0x04, 0x07, 0x0A, 0x0F, 0x12, 0x16, 0x17 };

// How long the SMC's answers take, to know what polling it costs (docs/research.md, run 3).
static uint32_t smc_calls;
static uint64_t smc_total_us;
static uint32_t smc_longest_us;

static uint64_t microseconds(void)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000000u + (uint64_t)now.tv_nsec / 1000u;
}

static bool smc_query(uint8_t command, uint8_t reply[16])
{
	bool allowed = false;
	for (size_t i = 0; i < sizeof READ_COMMANDS; i++)
		allowed |= READ_COMMANDS[i] == command;
	if (!allowed || !kx.hal_send_smc_message)
		return false;
	// The kernel copies 16 bytes each way; aligned as XDK titles align them.
	uint8_t request[16] __attribute__((aligned(16))) = { command };
	uint8_t answer[16] __attribute__((aligned(16))) = { 0 };
	const uint64_t start = microseconds();
	kx.hal_send_smc_message(request, answer);
	const uint32_t took = (uint32_t)(microseconds() - start);
	smc_calls++;
	smc_total_us += took;
	smc_longest_us = took > smc_longest_us ? took : smc_longest_us;
	memcpy(reply, answer, 16);
	return true;
}

const char *av_pack_name(uint8_t value)
{
	switch (value) {
	case 0x1F: return "HDMI";
	case 0x13: return "HDMI + audio";
	case 0x0F: return "Component";
	case 0x5B: return "VGA";
	case 0x43: return "Composite (TV)";
	case 0x4F: return "Composite (HD)";
	// Seen on console B (SMC 1.51) with a composite (RCA) cable: older SMCs number the packs their own way.
	case 0x03: return "Composite";
	default: return "unknown";
	}
}

const char *tray_name(uint8_t tray)
{
	static const char *const trays[] = { "open", "unknown", "closed", "opening", "closing" };
	return trays[tray % 5];
}

void smc_read_system(SystemInfo *info)
{
	if (!kx.hal_send_smc_message) {
		HLOG_E("smc: HalSendSMCMessage not found");
		return;
	}
	uint8_t reply[16];
	for (size_t i = 0; hlog_dumps() && i < sizeof READ_COMMANDS; i++) {
		hlog_step("smc: command %02X", READ_COMMANDS[i]);
		if (!smc_query(READ_COMMANDS[i], reply))
			continue;
		HLOG_D("smc: command 0x%02X:", READ_COMMANDS[i]);
		hlog_hex(reply, sizeof reply);
	}
	hlog_step("smc: read system state");
	info->smc_known = true;
	if (smc_query(0x12, reply)) {
		info->smc_major = reply[2];
		info->smc_minor = reply[3];
	}
	if (smc_query(0x01, reply))
		info->power_on_reason = reply[1];
	if (smc_query(0x0A, reply))
		info->tray = (uint8_t)((reply[1] & 0x0F) % 5);
	if (smc_query(0x0F, reply))
		info->av_pack = reply[1];
	if (smc_query(0x17, reply))
		info->vertical = reply[1] & 1;
	HLOG_I("smc: version %u.%u, power-on reason 0x%02X, tray %s, AV pack 0x%02X (%s), %s", info->smc_major,
		info->smc_minor, info->power_on_reason, tray_name(info->tray), info->av_pack, av_pack_name(info->av_pack),
		info->vertical ? "vertical" : "horizontal");
}

bool smc_poll_live(SystemInfo *info)
{
	uint8_t reply[16];
	bool changed = false;
	if (smc_query(0x0A, reply)) {
		const uint8_t tray = (uint8_t)((reply[1] & 0x0F) % 5);
		if (tray != info->tray) {
			HLOG_I("smc: tray %s -> %s", tray_name(info->tray), tray_name(tray));
			info->tray = tray;
			changed = true;
		}
	}
	if (smc_query(0x17, reply)) {
		const bool vertical = reply[1] & 1;
		if (vertical != info->vertical) {
			HLOG_I("smc: orientation now %s", vertical ? "vertical" : "horizontal");
			info->vertical = vertical;
			changed = true;
		}
	}
	return changed;
}

void smc_log_stats(void)
{
	if (smc_calls)
		HLOG_I("smc: %lu queries, %lu us on average, longest %lu us", (unsigned long)smc_calls,
			(unsigned long)(smc_total_us / smc_calls), (unsigned long)smc_longest_us);
}

const char *sensor_name(int sensor)
{
	static const char *const names[SENSORS] = { "CPU", "GPU", "EDRAM", "Board" };
	return sensor >= 0 && sensor < SENSORS ? names[sensor] : "?";
}

bool thermals_sample(Thermals *thermals)
{
	uint8_t reply[16];
	if (!smc_query(0x07, reply)) {
		thermals->failures++;
		return false;
	}
	float celsius[SENSORS];
	for (int s = 0; s < SENSORS; s++) {
		// Little-endian 8.8 fixed point.
		celsius[s] = (float)(reply[2 * s + 1] | reply[2 * s + 2] << 8) / 256.0f;
		// An answer of zeros, or one out of any range a working sensor gives, is not a reading.
		if (celsius[s] <= 0.0f || celsius[s] > 150.0f) {
			if (thermals->failures++ < 5)
				HLOG_E("smc: implausible temperature %d: %.2f", s, (double)celsius[s]);
			return false;
		}
	}
	const uint32_t slot = thermals->samples % THERMAL_HISTORY;
	for (int s = 0; s < SENSORS; s++) {
		thermals->now[s] = celsius[s];
		if (!thermals->known || celsius[s] < thermals->min[s])
			thermals->min[s] = celsius[s];
		if (!thermals->known || celsius[s] > thermals->max[s])
			thermals->max[s] = celsius[s];
		thermals->history[s][slot] = celsius[s];
	}
	if (!thermals->known)
		HLOG_I("smc: temps CPU %.1f, GPU %.1f, EDRAM %.1f, board %.1f C", (double)celsius[0],
			(double)celsius[1], (double)celsius[2], (double)celsius[3]);
	thermals->known = true;
	thermals->samples++;
	return true;
}

// Rules of thumb, not SMC limits (docs/research.md, "Health grades"): the chips run 45-75 C under load on a working
// console, so 80 is worth a look and 90 is near where it shuts down; the board sensor runs about 20 C cooler.
Grade sensor_grade(int sensor, float celsius)
{
	const float caution = sensor == SENSOR_BOARD ? 60.0f : 80.0f;
	const float bad = sensor == SENSOR_BOARD ? 70.0f : 90.0f;
	return celsius >= bad ? GRADE_BAD : celsius >= caution ? GRADE_CAUTION : GRADE_GOOD;
}

Grade thermals_grade(const Thermals *thermals)
{
	if (!thermals->known)
		return GRADE_UNKNOWN;
	Grade grade = GRADE_GOOD;
	for (int s = 0; s < SENSORS; s++)
		grade = grade_worst(grade, sensor_grade(s, thermals->now[s]));
	return grade;
}
