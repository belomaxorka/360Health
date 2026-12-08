// Host stand-in for xsdk's text.h, so probe/ui.c builds on a PC: tests/support/host.c records every draw instead of
// queueing glyphs. Same cell size and the same measure rule as xsdk (src/text.c): one cell per code point that is not
// a control character, longest line by line count.
#ifndef XSDK_TEXT_H
#define XSDK_TEXT_H

#include <stdint.h>

enum {
	XSDK_TEXT_CELL_WIDTH = 10,
	XSDK_TEXT_CELL_HEIGHT = 20,
};

void xsdk_text_draw(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *utf8);
void xsdk_text_measure(const char *utf8, uint32_t scale, uint32_t *width, uint32_t *height);

#endif
