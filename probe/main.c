// 360Health probe: runs every stage, writing probe.log beside the .xex, then shows a summary until Back is pressed.
// The log is written line by line, so if the console hangs, its last line names the step that hung.

#include <stdbool.h>
#include <stdint.h>

#include "kx.h"
#include "report.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/text.h"

#define PROBE_VERSION "0.3.0"

enum {
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	BEGIN_TIMEOUT_MS = 5000,
	CLEAR_ARGB = 0xFF101820,
	TITLE_ARGB = 0xFF7CDB5A,
	TEXT_ARGB = 0xFFE0E0E0,
	HINT_ARGB = 0xFF909090,
};

static void show_summary(void)
{
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("probe: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return;
	}
	uint32_t width = 0, height = 0;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("probe: xsdk_present_open failed: 0x%08X", (unsigned)status);
		xsdk_gpu_close();
		return;
	}
	status = xsdk_text_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("probe: xsdk_text_open failed: 0x%08X", (unsigned)status);
		xsdk_present_close();
		xsdk_gpu_close();
		return;
	}
	uint32_t last_results[4] = { UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX };
	for (;;) {
		// Any of the four controllers: the pad in use need not be controller 1.
		bool back = false;
		for (uint32_t pad = 0; pad < 4; pad++) {
			INPUT_STATE input = { 0 };
			const uint32_t result = XamInputGetState(pad, 0, &input);
			if (result != last_results[pad])
				xsdk_log_write("probe: XamInputGetState(%u) returned 0x%08X", (unsigned)pad, (unsigned)result);
			last_results[pad] = result;
			if (result == ERROR_SUCCESS && input.gamepad.buttons & (INPUT_GAMEPAD_BACK | INPUT_GAMEPAD_B)) {
				xsdk_log_write("probe: exit pressed on controller %u", (unsigned)pad + 1);
				back = true;
			}
		}
		if (back)
			break;
		uint32_t address;
		status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("probe: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			break;
		}
		xsdk_gpu_set_target(width, height);
		xsdk_text_draw(64, 40, 2, TITLE_ARGB, "360Health probe " PROBE_VERSION);
		xsdk_text_draw(64, 90, 1, TEXT_ARGB, report_text());
		xsdk_text_draw(64, (int32_t)height - 60, 1, HINT_ARGB, "Full details in probe.log beside the .xex. Back or B: exit");
		xsdk_gpu_resolve(address, width, height, CLEAR_ARGB);
		xsdk_present_end();
	}
	xsdk_text_close();
	xsdk_present_close();
	xsdk_gpu_close();
}

int main(void)
{
	xsdk_log_write("probe: 360Health probe " PROBE_VERSION);
	if (!kx_resolve())
		report("xboxkrnl.exe not found: nothing to probe");
	xsdk_log_write("probe: == system ==");
	probe_system();
	xsdk_log_write("probe: == smc ==");
	probe_smc();
	xsdk_log_write("probe: == disk ==");
	probe_disk();
	xsdk_log_write("probe: == devices ==");
	probe_devices();
	xsdk_log_write("probe: == done ==");
	show_summary();
	return 0;
}
