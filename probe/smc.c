// Read-only SMC queries (free60.org/Hardware/Console/SMC, landaire/LaunchCode smc.cpp).
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "kx.h"
#include "report.h"
#include "xsdk/log.h"

// Queries only. 0x8x and 0x9x set power, LEDs, fans and the tray, and are never sent.
static const uint8_t READ_COMMANDS[] = { 0x01, 0x04, 0x07, 0x0A, 0x0F, 0x12, 0x16, 0x17 };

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
	kx.hal_send_smc_message(request, answer);
	memcpy(reply, answer, 16);
	return true;
}

static float temperature(const uint8_t *reply, int index)
{
	return (float)(reply[2 * index + 1] | reply[2 * index + 2] << 8) / 256.0f;
}

static const char *av_pack_name(uint8_t value)
{
	switch (value) {
	case 0x1F: return "HDMI";
	case 0x13: return "HDMI + audio";
	case 0x0F: return "Component";
	case 0x5B: return "VGA";
	case 0x43: return "Composite (TV)";
	case 0x4F: return "Composite (HD)";
	default: return "unknown";
	}
}

void probe_smc(void)
{
	if (!kx.hal_send_smc_message) {
		report("SMC: HalSendSMCMessage not found");
		return;
	}
	uint8_t reply[16];
	for (size_t i = 0; i < sizeof READ_COMMANDS; i++) {
		if (!smc_query(READ_COMMANDS[i], reply))
			continue;
		xsdk_log_write("smc: command 0x%02X:", READ_COMMANDS[i]);
		report_hex(reply, sizeof reply);
	}
	if (smc_query(0x07, reply))
		report("Temps: CPU %.1f C, GPU %.1f C, EDRAM %.1f C, board %.1f C", (double)temperature(reply, 0),
			(double)temperature(reply, 1), (double)temperature(reply, 2), (double)temperature(reply, 3));
	if (smc_query(0x12, reply))
		report("SMC version: %u.%u", reply[2], reply[3]);
	if (smc_query(0x01, reply))
		report("Power-on reason: 0x%02X", reply[1]);
	if (smc_query(0x0A, reply)) {
		static const char *const trays[] = { "open", "unknown", "closed", "opening", "closing" };
		report("Tray: %s", trays[(reply[1] & 0x0F) % 5]);
	}
	if (smc_query(0x0F, reply))
		report("AV pack: 0x%02X (%s)", reply[1], av_pack_name(reply[1]));
	if (smc_query(0x17, reply))
		report("Orientation: %s", reply[1] & 1 ? "vertical" : "horizontal");
}
