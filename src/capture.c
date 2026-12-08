// Screenshots, in the screenshot build only (CMake -DHEALTH_SCREENSHOT=ON): Y saves the frame just resolved as a BMP
// beside the .xex. The frame lies in memory as a tiled A8R8G8B8 texture of the display's size, so xsdk's texture
// download untiles it; each pixel's bytes are B, G, R, A, which is a 32-bit BMP's own order.

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "health.h"
#include "hlog.h"
#include "xsdk/gpu.h"
#include "xsdk/present.h"
#include "xsdk/texture.h"

enum {
	MAX_WIDTH = 1920,
	FENCE_TIMEOUT_MS = 1000,
	BMP_HEADER_BYTES = 14 + 40,
};

static void put_le16(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v)
{
	put_le16(p, v);
	put_le16(p + 2, v >> 16);
}

bool capture_frame(uint32_t address, uint32_t width, uint32_t height, char *message, size_t message_bytes)
{
	const NTSTATUS waited = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	XsdkTexture frame;
	if (!NT_SUCCESS(waited) || width > MAX_WIDTH ||
		!NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width, height, 1, true))) {
		snprintf(message, message_bytes, "Could not read the frame (0x%08X)", (unsigned)waited);
		HLOG_E("capture: %s", message);
		return false;
	}
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));

	const time_t now = time(NULL);
	const struct tm *local = localtime(&now);
	char name[64] = "360Health-screen.bmp";
	if (local && local->tm_year >= 120)
		strftime(name, sizeof name, "360Health-screen-%Y%m%d-%H%M%S.bmp", local);
	FILE *file = fopen(name, "wb");
	if (!file) {
		snprintf(message, message_bytes, "Could not save %s: %s", name, strerror(errno));
		HLOG_E("capture: %s", message);
		return false;
	}

	const uint32_t row_bytes = width * 4;
	uint8_t header[BMP_HEADER_BYTES] = { 'B', 'M' };
	put_le32(header + 2, BMP_HEADER_BYTES + row_bytes * height);
	put_le32(header + 10, BMP_HEADER_BYTES);
	put_le32(header + 14, 40);
	put_le32(header + 18, width);
	put_le32(header + 22, height); // positive: rows bottom-up
	put_le16(header + 26, 1);
	put_le16(header + 28, 32);
	put_le32(header + 34, row_bytes * height);
	put_le32(header + 38, 2835); // 72 dpi
	put_le32(header + 42, 2835);
	fwrite(header, 1, sizeof header, file);

	static uint32_t row[MAX_WIDTH];
	for (uint32_t y = height; y-- > 0;) {
		xsdk_texture_download_rows(&frame, 0, y, 1, row, sizeof row);
		fwrite(row, 1, row_bytes, file);
	}
	const bool ok = !ferror(file);
	if (fclose(file) != 0 || !ok) {
		snprintf(message, message_bytes, "Could not write %s: %s", name, strerror(errno));
		HLOG_E("capture: %s", message);
		return false;
	}
	snprintf(message, message_bytes, "Saved %s", name);
	HLOG_I("capture: saved %s (%ux%u)", name, (unsigned)width, (unsigned)height);
	return true;
}
