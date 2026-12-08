// 360Health: reads the hard drive's SMART data and the console's state once, then shows them in three tabs, refreshing
// the temperatures, the tray and the orientation every second, until B or Back is pressed. X saves a text report beside the .xex.
// The log, 360Health.log beside the .xex, is written line by line: if the console hangs, its last line names the step.

#include <stdbool.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>

#include "health.h"
#include "kx.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/text.h"

#define PROBE_VERSION "0.5.0"

const char app_version[] = PROBE_VERSION;

enum {
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	BEGIN_TIMEOUT_MS = 5000,
	CLEAR_ARGB = 0xFF101820,
	THERMAL_PERIOD_MS = 1000,
	STATUS_MS = 6000,
	PADS = 4,
	TAB_PREVIOUS = INPUT_GAMEPAD_LEFT_SHOULDER | INPUT_GAMEPAD_DPAD_LEFT,
	TAB_NEXT = INPUT_GAMEPAD_RIGHT_SHOULDER | INPUT_GAMEPAD_DPAD_RIGHT,
	EXIT_BUTTONS = INPUT_GAMEPAD_BACK | INPUT_GAMEPAD_B,
};

static SystemInfo system_info;
static Thermals thermals;
static DiskInfo disk;
static UiState ui;

static uint64_t now_ms(void)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
}

// The buttons any of the four controllers has down: the pad in use need not be controller 1.
static uint16_t buttons_down(void)
{
	static uint32_t last_results[PADS] = { UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX };
	uint16_t buttons = 0;
	for (uint32_t pad = 0; pad < PADS; pad++) {
		INPUT_STATE input = { 0 };
		const uint32_t result = XamInputGetState(pad, 0, &input);
		if (result != last_results[pad])
			xsdk_log_write("input: XamInputGetState(%u) returned 0x%08X", (unsigned)pad, (unsigned)result);
		last_results[pad] = result;
		if (result == ERROR_SUCCESS)
			buttons |= input.gamepad.buttons;
	}
	return buttons;
}

static void scroll_smart(int rows)
{
	const int shown = ui_smart_rows(&ui);
	const int last = disk.attribute_count > shown ? disk.attribute_count - shown : 0;
	ui.smart_scroll += rows;
	ui.smart_scroll = ui.smart_scroll < 0 ? 0 : ui.smart_scroll > last ? last : ui.smart_scroll;
}

// Acts on the buttons pressed since the last frame; false to exit.
static bool handle_input(uint64_t now)
{
	static uint16_t held;
	const uint16_t down = buttons_down();
	const uint16_t pressed = (uint16_t)(down & ~held);
	held = down;
	if (pressed & EXIT_BUTTONS) {
		xsdk_log_write("input: exit pressed (buttons 0x%04X)", pressed);
		return false;
	}
	if (pressed & TAB_PREVIOUS)
		do
			ui.tab = (ui.tab + TABS - 1) % TABS;
		while (!ui_tab_shown(&ui, ui.tab));
	if (pressed & TAB_NEXT)
		do
			ui.tab = (ui.tab + 1) % TABS;
		while (!ui_tab_shown(&ui, ui.tab));
	if (ui.tab == ui_scroll_tab(&ui) && pressed & INPUT_GAMEPAD_DPAD_UP)
		scroll_smart(-1);
	if (ui.tab == ui_scroll_tab(&ui) && pressed & INPUT_GAMEPAD_DPAD_DOWN)
		scroll_smart(1);
	if (pressed & INPUT_GAMEPAD_X) {
		ui.status_ok = report_export(&system_info, &thermals, &disk, ui.status, sizeof ui.status);
		ui.status_until_ms = now + STATUS_MS;
	}
	return true;
}

static void run_ui(void)
{
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("ui: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return;
	}
	uint32_t width = 0, height = 0;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("ui: xsdk_present_open failed: 0x%08X", (unsigned)status);
		xsdk_gpu_close();
		return;
	}
	status = xsdk_text_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("ui: xsdk_text_open failed: 0x%08X", (unsigned)status);
		xsdk_present_close();
		xsdk_gpu_close();
		return;
	}
	ui.compact = width < 1280 || height < 720;
	xsdk_log_write("ui: %ux%u, %s layout", (unsigned)width, (unsigned)height, ui.compact ? "compact" : "full");
	uint64_t next_sample = now_ms() + THERMAL_PERIOD_MS;
	for (;;) {
		const uint64_t now = now_ms();
		if (!handle_input(now))
			break;
		if (now >= next_sample) {
			thermals_sample(&thermals);
			smc_poll_live(&system_info);
			// Catch up without bursts if a frame ran long.
			next_sample += THERMAL_PERIOD_MS;
			if (next_sample <= now)
				next_sample = now + THERMAL_PERIOD_MS;
		}
		uint32_t address;
		status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("ui: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			break;
		}
		xsdk_gpu_set_target(width, height);
		ui_draw(width, height, &ui, &system_info, &thermals, &disk, now);
		xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
		xsdk_present_end();
	}
	xsdk_log_write("ui: %lu temperature samples, %lu failed", (unsigned long)thermals.samples,
		(unsigned long)thermals.failures);
	smc_log_stats();
	xsdk_text_close();
	xsdk_present_close();
	xsdk_gpu_close();
}

int main(void)
{
	xsdk_log_write("360Health " PROBE_VERSION);
	ui.started_ms = now_ms();
	if (!kx_resolve())
		xsdk_log_write("main: xboxkrnl.exe not found: nothing to read");
	xsdk_log_write("main: == system ==");
	system_read(&system_info);
	thermals_sample(&thermals);
	xsdk_log_write("main: == disk ==");
	disk_read(&disk);
	// The object listing uses unconfirmed prototypes: only on request.
	struct stat ignored;
	if (stat("devices.txt", &ignored) == 0) {
		xsdk_log_write("main: == devices ==");
		devices_log();
	}
	xsdk_log_write("main: == ui ==");
	run_ui();
	return 0;
}
