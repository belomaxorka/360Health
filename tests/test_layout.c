// Layout: probe/ui.c draws every tab of both layouts, for every scene, through a recording xsdk_text_draw. Every
// glyph must be inside the frame (the compact layout: inside the 10% title-safe area), no two draws may cover the same
// cells (a badge's label over its blocks aside), and a frame stays under the glyphs xsdk draws without waiting.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "health.h"
#include "host.h"
#include "scenes.h"
#include "xsdk/text.h"

enum {
	CELL_W = XSDK_TEXT_CELL_WIDTH,
	CELL_H = XSDK_TEXT_CELL_HEIGHT,
	// xsdk's text ring holds 4096 glyphs; past 3072 in a frame the CPU may wait for the GPU (docs: ui.c's header).
	GLYPH_BUDGET = 3072,
	// The full layout's margins (ui.c: MARGIN, the header's top).
	FULL_MARGIN_X = 64,
	FULL_MARGIN_Y = 34,
};

typedef struct {
	int32_t left, top, right, bottom;
} Rect;

// Whether text is only copies of glyph (a UTF-8 string).
static bool only(const char *text, const char *glyph)
{
	const size_t length = strlen(glyph);
	if (!text[0])
		return false;
	for (const char *s = text; *s; s += length)
		if (strncmp(s, glyph, length) != 0)
			return false;
	return true;
}

// The pixels a draw inks. A rule (─) is a line through its cells' middle rows, so ui.c may nudge one 4 px down
// into the next row's cells without covering their text: count only rows 8-11 of its cells.
static Rect draw_rect(const Draw *draw)
{
	const int32_t scale = (int32_t)draw->scale;
	const Rect cells = { draw->x, draw->y, draw->x + draw->cells * CELL_W * scale, draw->y + CELL_H * scale };
	if (only(draw->text, "─"))
		return (Rect){ cells.left, cells.top + 8 * scale, cells.right, cells.top + 12 * scale };
	return cells;
}

static bool inside(Rect inner, Rect outer)
{
	return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
		inner.bottom <= outer.bottom;
}

static bool intersect(Rect a, Rect b)
{
	return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

// A badge's background: blocks only, its label drawn over it.
static bool all_blocks(const char *text)
{
	return only(text, "█");
}

static void dump_frame(void)
{
	for (int i = 0; i < draw_count; i++)
		fprintf(stderr, "    [%2d] x %4d y %4d scale %u cells %3d  \"%s\"\n", i, draws[i].x, draws[i].y,
			draws[i].scale, draws[i].cells, draws[i].text);
}

// Checks the frame just drawn; returns the number of problems (each reported once).
static int check_frame(uint32_t width, uint32_t height, bool compact, bool report)
{
	const Rect area = compact ? (Rect){ (int32_t)width / 10, (int32_t)height / 10, (int32_t)width - (int32_t)width / 10,
					     (int32_t)height - (int32_t)height / 10 }
				  : (Rect){ FULL_MARGIN_X, FULL_MARGIN_Y, (int32_t)width - FULL_MARGIN_X,
					     (int32_t)height - FULL_MARGIN_Y };
	int problems = 0, glyphs = 0;
#define PROBLEM(...) \
	do { \
		problems++; \
		if (report) \
			CHECK_REPORT(false, __VA_ARGS__); \
	} while (0)
	for (int i = 0; i < draw_count; i++) {
		const Draw *d = &draws[i];
		glyphs += d->cells;
		if (d->newline)
			PROBLEM("draw %d holds a newline: \"%s\"", i, d->text);
		if (d->scale < 1 || d->scale > 8)
			PROBLEM("draw %d at scale %u", i, d->scale);
		if (!d->cells)
			continue;
		const Rect r = draw_rect(d);
		if (!inside(r, area))
			PROBLEM("draw %d (%d,%d)-(%d,%d) leaves the %s area (%d,%d)-(%d,%d): \"%s\"", i, r.left, r.top, r.right,
				r.bottom, compact ? "title-safe" : "frame's", area.left, area.top, area.right, area.bottom, d->text);
		for (int j = 0; j < i; j++) {
			const Draw *e = &draws[j];
			if (!e->cells || !intersect(r, draw_rect(e)))
				continue;
			const bool badge = (all_blocks(e->text) && inside(r, draw_rect(e))) ||
				(all_blocks(d->text) && inside(draw_rect(e), r));
			if (!badge)
				PROBLEM("draws %d and %d overlap: \"%s\" at (%d,%d) and \"%s\" at (%d,%d)", j, i, e->text, e->x,
					e->y, d->text, d->x, d->y);
		}
	}
	if (glyphs >= GLYPH_BUDGET)
		PROBLEM("%d glyphs in a frame, the budget is %d", glyphs, GLYPH_BUDGET);
#undef PROBLEM
	return problems;
}

static const struct {
	uint32_t width, height;
} SIZES[] = {
	{ 1280, 720 }, // every progressive output (HDMI, VGA, component 480p/720p/1080p), scaled
	{ 1920, 1080 }, // an interlaced 1080i kernel mode, if xsdk ever gets one
	{ 640, 480 }, // NTSC composite (run 4)
	{ 720, 480 },
	{ 720, 576 }, // PAL 576i, untested on hardware
};

static int max_glyphs;

static void render_all(void)
{
	static char long_status[128];
	memset(long_status, 'W', sizeof long_status - 1);
	memcpy(long_status, "Could not save 360Health-20261209-235959.txt: ", 46);
	for (size_t size = 0; size < sizeof SIZES / sizeof *SIZES; size++) {
		const uint32_t width = SIZES[size].width, height = SIZES[size].height;
		const bool compact = ui_wants_compact(width, height);
		for (Scene scene = 0; scene < SCENES; scene++) {
			static SystemInfo system;
			static Thermals thermals;
			static DiskInfo disk;
			scene_build(scene, &system, &thermals, &disk);
			for (int tab = 0; tab < TABS; tab++) {
				UiState ui = { .compact = compact, .tab = tab, .started_ms = 1000 };
				if (!ui_tab_shown(&ui, tab))
					continue;
				const int rows = ui_smart_rows(&ui);
				const int last_scroll = disk.attribute_count > rows ? disk.attribute_count - rows : 0;
				for (int variant = 0; variant < 4; variant++) {
					ui.smart_scroll = variant & 1 ? last_scroll : 0;
					ui.status[0] = 0;
					if (variant & 2) {
						snprintf(ui.status, sizeof ui.status, "%s", long_status);
						ui.status_until_ms = UINT64_MAX;
						ui.status_ok = false;
					}
					draws_clear();
					ui_draw(width, height, &ui, &system, &thermals, &disk, 3726000);
					CHECK_CONTEXT("%ux%u %s, %s, tab %d, scroll %d%s", width, height, compact ? "compact" : "full",
						scene_name(scene), tab, ui.smart_scroll, ui.status[0] ? ", long status" : "");
					int glyphs = 0;
					for (int i = 0; i < draw_count; i++)
						glyphs += draws[i].cells;
					max_glyphs = glyphs > max_glyphs ? glyphs : max_glyphs;
					if (check_frame(width, height, compact, true) && getenv("LAYOUT_DUMP"))
						dump_frame();
				}
			}
		}
	}
	CHECK_CONTEXT("%s", "");
}

// The 0.4.0 bug: the full layout drawn into composite's 640x480. The checks must see it, and ui_wants_compact must
// keep it from happening.
static void test_checker_sees_overflow(void)
{
	CHECK_CONTEXT("full layout in 640x480");
	CHECK(ui_wants_compact(640, 480));
	CHECK(ui_wants_compact(1279, 720));
	CHECK(ui_wants_compact(1280, 719));
	CHECK(!ui_wants_compact(1280, 720));
	CHECK(!ui_wants_compact(1920, 1080));
	static SystemInfo system;
	static Thermals thermals;
	static DiskInfo disk;
	scene_build(SCENE_A, &system, &thermals, &disk);
	UiState ui = { .compact = false, .tab = TAB_HDD };
	draws_clear();
	ui_draw(640, 480, &ui, &system, &thermals, &disk, 0);
	CHECK_REPORT(check_frame(640, 480, true, false) > 0, "the checks miss the full layout in a 640x480 frame");
	CHECK_CONTEXT("%s", "");
}

int main(void)
{
	render_all();
	test_checker_sees_overflow();
	printf("layout: busiest frame %d glyphs of %d\n", max_glyphs, GLYPH_BUDGET);
	return check_done("layout");
}
