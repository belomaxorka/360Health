// Read-only SMC queries (free60.org/Hardware/Console/SMC, landaire/LaunchCode smc.cpp). What the answers mean is
// smc_parse.c's.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "health.h"
#include "kx.h"
#include "hlog.h"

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
	if (!smc_allowed(command) || !kx.hal_send_smc_message)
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

void smc_read_system(SystemInfo *info)
{
	if (!kx.hal_send_smc_message) {
		HLOG_E("smc: HalSendSMCMessage not found");
		return;
	}
	uint8_t reply[16];
	for (size_t i = 0; hlog_dumps() && i < SMC_READ_COMMANDS; i++) {
		hlog_step("smc: command %02X", smc_read_commands[i]);
		if (!smc_query(smc_read_commands[i], reply))
			continue;
		HLOG_D("smc: command 0x%02X:", smc_read_commands[i]);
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

bool thermals_sample(Thermals *thermals)
{
	uint8_t reply[16];
	if (!smc_query(0x07, reply)) {
		thermals->failures++;
		return false;
	}
	return thermals_add(thermals, reply);
}
