// What the SMC's answers mean, and how the temperatures are graded; no kernel calls. The queries are smc.c's.
#include <stdbool.h>
#include <stdint.h>

#include "health.h"
#include "hlog.h"

// Queries only. 0x8x and 0x9x set power, LEDs, fans and the tray, and are never sent.
const uint8_t smc_read_commands[SMC_READ_COMMANDS] = { 0x01, 0x04, 0x07, 0x0A, 0x0F, 0x12, 0x16, 0x17 };

bool smc_allowed(uint8_t command)
{
	bool allowed = false;
	for (size_t i = 0; i < SMC_READ_COMMANDS; i++)
		allowed |= smc_read_commands[i] == command;
	return allowed;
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

// Not the SMC's but the kernel's: it writes the board into the top nibble of XboxHardwareInfo->Flags at boot
// (xkelib kernel/console_type.h, CONSOLE_TYPE_*). 0 to 3 are the phats, 4 to 6 the slims.
const char *board_name(uint32_t hardware_flags)
{
	static const char *const boards[] = { "Xenon", "Zephyr", "Falcon", "Jasper", "Trinity", "Corona", "Winchester" };
	const uint32_t type = hardware_flags >> 28;
	return type < sizeof boards / sizeof boards[0] ? boards[type] : "unknown";
}

const char *sensor_name(int sensor)
{
	static const char *const names[SENSORS] = { "CPU", "GPU", "EDRAM", "Board" };
	return sensor >= 0 && sensor < SENSORS ? names[sensor] : "?";
}

bool thermals_add(Thermals *thermals, const uint8_t reply[16])
{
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

// Rules of thumb, not SMC limits (the console runs): the chips run 45-75 C under load on a working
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

const char *grade_name(Grade grade)
{
	switch (grade) {
	case GRADE_GOOD: return "GOOD";
	case GRADE_CAUTION: return "CAUTION";
	case GRADE_BAD: return "BAD";
	default: return "UNKNOWN";
	}
}

Grade grade_worst(Grade a, Grade b)
{
	return a > b ? a : b;
}
