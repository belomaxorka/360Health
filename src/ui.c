// The tabs, drawn as text only: the font's block and box glyphs make the badges, bars and graphs.
// Two layouts: the full one for 1280x720, and a compact one for smaller outputs, such as the 640x480 a composite cable
// gives, inside the title-safe area (10% in from each edge), as SD TVs crop the picture's edges.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "health.h"
#include "xsdk/text.h"

#define BLOCK "█"
#define SHADE "░"
#define RULE "─"
#define DOT "●"
#define DEGREES "°"

enum {
	CELL_W = XSDK_TEXT_CELL_WIDTH,
	CELL_H = XSDK_TEXT_CELL_HEIGHT,

	// The full layout's fixed positions, in 1280x720.
	MARGIN = 64,
	CONTENT_Y = 146,
	FOOTER_Y = 640,
	// The HDD tab's SMART table.
	TABLE_X = 620,

	// The compact layout: rows of one cell from the safe area's top.
	COMPACT_CONTENT_ROW = 3,
	COMPACT_FOOTER_ROW = 17,

	BACKGROUND_ARGB = 0xFF101820,
	ACCENT_ARGB = 0xFF7CDB5A,
	TEXT_ARGB = 0xFFE8E8E8,
	LABEL_ARGB = 0xFF8C99A6,
	DIM_ARGB = 0xFF34424F,
	TAB_ARGB = 0xFF1E2B37,
	GOOD_ARGB = 0xFF5BCB5B,
	CAUTION_ARGB = 0xFFF2C037,
	BAD_ARGB = 0xFFE5484D,
	UNKNOWN_ARGB = 0xFF8C99A6,
	HISTORY_ARGB = 0xFF5A9BD8,
};

// Where this frame draws: the full layout's margins, or the compact one's safe area.
static struct {
	bool compact;
	int32_t left, top, right, bottom;
	// Cells from a field's label to its value.
	int value_column;
} frame;

static int32_t row_y(int row)
{
	return frame.top + row * CELL_H;
}

// The cells from x to the right edge.
static int cells_left(int32_t x)
{
	return (int)((frame.right - x) / CELL_W);
}

// Copies at most cells code points of utf8.
static void fit(char *out, size_t out_bytes, const char *utf8, int cells)
{
	size_t n = 0;
	for (int count = 0; utf8[n] && n + 1 < out_bytes; n++) {
		if (((unsigned char)utf8[n] & 0xC0) != 0x80 && count++ == cells)
			break;
		out[n] = utf8[n];
	}
	out[n] = 0;
}

static void text(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *format, ...)
	__attribute__((format(printf, 5, 6)));

// Formats and draws a line, cut at the right edge.
static void text(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *format, ...)
{
	char line[1024], cut[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof line, format, args);
	va_end(args);
	fit(cut, sizeof cut, line, cells_left(x) / (int)scale);
	xsdk_text_draw(x, y, scale, argb, cut);
}

static uint32_t text_width(const char *utf8, uint32_t scale)
{
	uint32_t width = 0, height = 0;
	xsdk_text_measure(utf8, scale, &width, &height);
	return width;
}

static uint32_t grade_argb(Grade grade)
{
	switch (grade) {
	case GRADE_GOOD: return GOOD_ARGB;
	case GRADE_CAUTION: return CAUTION_ARGB;
	case GRADE_BAD: return BAD_ARGB;
	default: return UNKNOWN_ARGB;
	}
}

// count copies of a glyph, for blocks and rules.
static void repeat(char *out, size_t out_bytes, const char *glyph, int count)
{
	size_t n = 0;
	const size_t glyph_bytes = strlen(glyph);
	for (int i = 0; i < count && n + glyph_bytes < out_bytes; i++, n += glyph_bytes)
		memcpy(out + n, glyph, glyph_bytes);
	out[n] = 0;
}

// label in background_argb's blocks, a cell of padding each side; returns its width in pixels.
static uint32_t badge(int32_t x, int32_t y, uint32_t scale, uint32_t background_argb, uint32_t text_argb, const char *label)
{
	const int cells = (int)(text_width(label, 1) / CELL_W) + 2;
	char blocks[64 * 3 + 1];
	repeat(blocks, sizeof blocks, BLOCK, cells);
	xsdk_text_draw(x, y, scale, background_argb, blocks);
	xsdk_text_draw(x + (int32_t)(CELL_W * scale), y, scale, text_argb, label);
	return (uint32_t)cells * CELL_W * scale;
}

static void rule(int32_t y)
{
	char line[128 * 3 + 1];
	repeat(line, sizeof line, RULE, cells_left(frame.left));
	xsdk_text_draw(frame.left, y, 1, DIM_ARGB, line);
}

// A label and its value, the value at a fixed column and cut at the right edge.
static void field(int32_t x, int32_t y, uint32_t value_argb, const char *label, const char *value)
{
	xsdk_text_draw(x, y, 1, LABEL_ARGB, label);
	text(x + frame.value_column * CELL_W, y, 1, value_argb, "%s", value);
}

// A bar of cells from 20 to 100 C, filled up to celsius.
static void temperature_bar(int32_t x, int32_t y, int cells, float celsius, uint32_t argb)
{
	enum { FROM = 20, TO = 100 };
	int filled = (int)((celsius - FROM) / (TO - FROM) * (float)cells + 0.5f);
	filled = filled < 0 ? 0 : filled > cells ? cells : filled;
	char bar[THERMAL_HISTORY * 3 + 1];
	repeat(bar, sizeof bar, BLOCK, filled);
	xsdk_text_draw(x, y, 1, argb, bar);
	repeat(bar, sizeof bar, SHADE, cells - filled);
	xsdk_text_draw(x + filled * CELL_W, y, 1, DIM_ARGB, bar);
}

bool ui_wants_compact(uint32_t width, uint32_t height)
{
	return width < 1280 || height < 720;
}

bool ui_tab_shown(const UiState *ui, int tab)
{
	// The full layout has room for the SMART table on the HDD tab.
	return tab != TAB_SMART || ui->compact;
}

int ui_scroll_tab(const UiState *ui)
{
	return ui->compact ? TAB_SMART : TAB_HDD;
}

int ui_smart_rows(const UiState *ui)
{
	return ui->compact ? 12 : 19;
}

// ---- Header, tabs and footer ----

static const char *const TAB_NAMES[TABS] = { "HDD", "SMART", "Thermals", "System" };

static Grade tab_grade(int tab, const Thermals *thermals, const DiskInfo *disk)
{
	switch (tab) {
	case TAB_HDD: return disk->grade;
	case TAB_THERMALS: return thermals_grade(thermals);
	default: return GRADE_UNKNOWN;
	}
}

static void draw_tabs(int32_t y, const UiState *ui, const Thermals *thermals, const DiskInfo *disk)
{
	int32_t x = frame.left;
	for (int tab = 0; tab < TABS; tab++) {
		if (!ui_tab_shown(ui, tab))
			continue;
		const bool selected = tab == ui->tab;
		x += (int32_t)badge(x, y, 1, selected ? ACCENT_ARGB : TAB_ARGB, selected ? BACKGROUND_ARGB : LABEL_ARGB,
			TAB_NAMES[tab]);
		if (tab == TAB_HDD || tab == TAB_THERMALS)
			xsdk_text_draw(x + 6, y, 1, grade_argb(tab_grade(tab, thermals, disk)), DOT);
		x += (frame.compact ? 2 : 3) * CELL_W;
	}
}

static void draw_header(const UiState *ui, const Thermals *thermals, const DiskInfo *disk)
{
	const Grade overall = grade_worst(disk->grade, thermals_grade(thermals));
	const char *name = grade_name(overall);
	if (frame.compact) {
		xsdk_text_draw(frame.left, row_y(0), 1, ACCENT_ARGB, "360Health");
		text(frame.left + 10 * CELL_W, row_y(0), 1, LABEL_ARGB, "%s", app_version);
		const int32_t badge_x = frame.right - (int32_t)(strlen(name) + 2) * CELL_W;
		badge(badge_x, row_y(0), 1, grade_argb(overall), BACKGROUND_ARGB, name);
		xsdk_text_draw(badge_x - 8 * CELL_W, row_y(0), 1, LABEL_ARGB, "Console");
		draw_tabs(row_y(1) + 4, ui, thermals, disk);
		rule(row_y(2) + 4);
		return;
	}
	xsdk_text_draw(MARGIN, 34, 2, ACCENT_ARGB, "360Health");
	text(MARGIN + (int32_t)text_width("360Health", 2) + 14, 52, 1, LABEL_ARGB, "%s", app_version);
	const uint32_t badge_width = (uint32_t)(strlen(name) + 2) * CELL_W * 2;
	const int32_t badge_x = (int32_t)(frame.right - (int32_t)badge_width);
	badge(badge_x, 34, 2, grade_argb(overall), BACKGROUND_ARGB, name);
	xsdk_text_draw(badge_x - (int32_t)text_width("Console health", 1) - 16, 52, 1, LABEL_ARGB, "Console health");
	draw_tabs(96, ui, thermals, disk);
	rule(124);
}

static void draw_footer(const UiState *ui, uint64_t now_ms)
{
	const int32_t rule_y = frame.compact ? row_y(COMPACT_FOOTER_ROW) : (int32_t)FOOTER_Y;
	const int32_t y = frame.compact ? row_y(COMPACT_FOOTER_ROW + 1) : (int32_t)FOOTER_Y + 16;
	rule(rule_y);
	const bool status = ui->status[0] && now_ms < ui->status_until_ms;
	const uint32_t status_argb = ui->status_caution ? CAUTION_ARGB : ui->status_ok ? GOOD_ARGB : BAD_ARGB;
	const bool scrolls = ui->tab == ui_scroll_tab(ui);
	if (frame.compact) {
		// No room for both: the status shows in place of the hints while it lasts.
		if (status)
			text(frame.left, y, 1, status_argb, "%s", ui->status);
		else
			xsdk_text_draw(frame.left, y, 1, LABEL_ARGB,
				scrolls ? "LB/RB Tab  ↑↓ Scroll  X Report  B Exit" : "LB/RB Tab  X Save report  B Exit");
		return;
	}
	const char *const hints =
		scrolls ? "LB/RB Tab    ↑↓ Scroll    X Save report    B Exit" : "LB/RB Tab    X Save report    B Exit";
	const int32_t status_x = status ? frame.right - (int32_t)text_width(ui->status, 1) : frame.right;
	// A status that would run into the hints (narrow 4:3 frames, long messages) shows in their place while it lasts.
	const int32_t left = MARGIN;
	if (!status || left + (int32_t)text_width(hints, 1) + 2 * (int32_t)CELL_W <= status_x)
		xsdk_text_draw(left, y, 1, LABEL_ARGB, hints);
	if (status)
		text(status_x < left ? left : status_x, y, 1, status_argb, "%s", ui->status);
}

// ---- HDD ----

// A counter's value, coloured when it is above zero.
static void counter_field(int32_t x, int32_t y, const DiskInfo *disk, const char *label, uint8_t id)
{
	const SmartAttribute *attribute = smart_find(disk, id);
	char value[48];
	if (!attribute) {
		field(x, y, LABEL_ARGB, label, "-");
		return;
	}
	snprintf(value, sizeof value, "%lu", (unsigned long)(uint32_t)attribute->raw);
	field(x, y, attribute->grade == GRADE_GOOD && (uint32_t)attribute->raw ? CAUTION_ARGB : grade_argb(attribute->grade),
		label, value);
}

static Grade wear_grade(const DiskInfo *disk)
{
	if (!disk->have_wear)
		return GRADE_UNKNOWN;
	return disk->wear_percent >= 100 ? GRADE_BAD : disk->wear_percent >= 90 ? GRADE_CAUTION : GRADE_GOOD;
}

// The drive's fields from y, a row apart, and gap more before the counters. The compact layout has 13 rows for them,
// so it puts serial and firmware, SMART and the self-check, and power-on time and cycles on one row each.
static void hdd_fields(int32_t x, int32_t y, int32_t row, int32_t gap, const DiskInfo *disk)
{
	const bool compact = frame.compact;
	char value[96];
#ifdef HEALTH_SCREENSHOT
	// Screenshots get published: the serial as reports show it.
	char serial[sizeof disk->serial];
	report_masked_serial(disk->serial, serial, sizeof serial);
#else
	const char *serial = disk->serial;
#endif
	field(x, y, TEXT_ARGB, "Model", disk->model);
	y += row;
	disk_type_text(disk, value, sizeof value);
	field(x, y, disk->type == DRIVE_TYPE_UNKNOWN ? LABEL_ARGB : TEXT_ARGB, "Type", value);
	y += row;
	if (compact) {
		snprintf(value, sizeof value, "%s / %s", serial, disk->firmware);
		field(x, y, TEXT_ARGB, "Serial / firmware", value);
		y += row;
	} else {
		field(x, y, TEXT_ARGB, "Serial", serial);
		y += row;
		field(x, y, TEXT_ARGB, "Firmware", disk->firmware);
		y += row;
	}
	snprintf(value, sizeof value, "%.1f GB", (double)disk->sectors * 512.0 / 1e9);
	field(x, y, TEXT_ARGB, "Capacity", value);
	y += row;
	Grade self_check = GRADE_UNKNOWN;
	if (disk->smart_status == SMART_STATUS_PASSED)
		self_check = GRADE_GOOD;
	else if (disk->smart_status == SMART_STATUS_FAILING)
		self_check = GRADE_BAD;
	if (compact) {
		snprintf(value, sizeof value, "%s%s", smart_status_name(disk->smart_status),
			!disk->smart_supported ? ", SMART not supported" : !disk->smart_enabled ? ", SMART disabled" : "");
		field(x, y, disk->smart_enabled ? grade_argb(self_check) : CAUTION_ARGB, "Drive self-check", value);
		y += row;
	} else {
		snprintf(value, sizeof value, "%s, %s", disk->smart_supported ? "supported" : "not supported",
			disk->smart_enabled ? "enabled" : "disabled");
		field(x, y, disk->smart_enabled ? TEXT_ARGB : CAUTION_ARGB, "SMART", value);
		y += row;
		field(x, y, grade_argb(self_check), "Drive self-check", smart_status_name(disk->smart_status));
		y += row;
	}
	if (disk->have_temperature_range && (disk->temperature_from_log || disk->temperature_range_from_log))
		snprintf(value, sizeof value, "%u " DEGREES "C  (%u-%u, dev. stats)", disk->temperature,
			disk->temperature_min, disk->temperature_max);
	else if (disk->have_temperature_range)
		snprintf(value, sizeof value, "%u " DEGREES "C  (lifetime %u-%u)", disk->temperature, disk->temperature_min,
			disk->temperature_max);
	else
		snprintf(value, sizeof value, "%u " DEGREES "C%s", disk->temperature,
			disk->temperature_from_log ? "  (dev. stats)" : "");
	field(x, y, disk->have_temperature ? TEXT_ARGB : LABEL_ARGB, "Temperature", disk->have_temperature ? value : "-");
	y += row;
	uint32_t hours = 0;
	const bool have_hours = disk_power_on_hours(disk, &hours);
	const SmartAttribute *cycles = smart_find(disk, 0x0C);
	if (compact) {
		if (cycles)
			snprintf(value, sizeof value, "%lu h, %lu cycles", (unsigned long)hours,
				(unsigned long)(uint32_t)cycles->raw);
		else
			snprintf(value, sizeof value, "%lu h", (unsigned long)hours);
		field(x, y, have_hours ? TEXT_ARGB : LABEL_ARGB, "Power-on time", have_hours ? value : "-");
		y += row;
	} else {
		snprintf(value, sizeof value, "%lu h (%.1f days)", (unsigned long)hours, (double)hours / 24.0);
		field(x, y, have_hours ? TEXT_ARGB : LABEL_ARGB, "Power-on time", have_hours ? value : "-");
		y += row;
		snprintf(value, sizeof value, "%lu", cycles ? (unsigned long)(uint32_t)cycles->raw : 0ul);
		field(x, y, cycles ? TEXT_ARGB : LABEL_ARGB, "Power cycles", cycles ? value : "-");
		y += row;
	}
	disk_wear_text(disk, value, sizeof value);
	const Grade wear = wear_grade(disk);
	field(x, y, wear == GRADE_UNKNOWN ? LABEL_ARGB : wear == GRADE_GOOD ? TEXT_ARGB : grade_argb(wear), "Life used",
		value);
	y += row;
	disk_written_text(disk, value, sizeof value);
	field(x, y, disk->written_source == SOURCE_NONE ? LABEL_ARGB : TEXT_ARGB, "Data written", value);
	y += row + gap;
	counter_field(x, y, disk, "Reallocated", 0x05);
	y += row;
	counter_field(x, y, disk, "Pending", 0xC5);
	y += row;
	counter_field(x, y, disk, "Uncorrectable", 0xC6);
	y += row;
	counter_field(x, y, disk, "CRC errors", 0xC7);
}

// The SMART table from y: a header, then rows of name_cells-wide names and raw_cells-wide raw values.
static void smart_table(int32_t x, int32_t y, int32_t row, int name_cells, int raw_cells, const UiState *ui,
	const DiskInfo *disk)
{
	if (!disk->have_smart) {
		xsdk_text_draw(x, y, 1, LABEL_ARGB, "SMART data not available");
		return;
	}
	text(x, y, 1, LABEL_ARGB, "ID  %-*s  Cur Wst Thr %*s", name_cells, "Attribute", raw_cells, "Raw");
	y += frame.compact ? row : row + 7;
	const int rows = ui_smart_rows(ui);
	for (int i = ui->smart_scroll; i < disk->attribute_count && i < ui->smart_scroll + rows; i++, y += row) {
		const SmartAttribute *a = &disk->attributes[i];
		char raw[32];
		smart_raw_text(a, raw, sizeof raw);
		text(x, y, 1, a->grade == GRADE_GOOD ? TEXT_ARGB : grade_argb(a->grade), "%02X  %-*.*s  %3u %3u %3u %*s",
			a->id, name_cells, name_cells, smart_name(a->id), a->value, a->worst, a->threshold, raw_cells, raw);
	}
	if (disk->attribute_count > rows) {
		const int last = ui->smart_scroll + rows < disk->attribute_count ? ui->smart_scroll + rows
										  : disk->attribute_count;
		text(x, y + (frame.compact ? 0 : 4), 1, LABEL_ARGB, "%s%s rows %d-%d of %d", ui->smart_scroll > 0 ? "▲" : " ",
			last < disk->attribute_count ? "▼" : " ", ui->smart_scroll + 1, last, disk->attribute_count);
	}
}

// The verdict: a badge, its reason beside it (compact) or below it, or why there is none. Returns the next free y.
static int32_t hdd_verdict(int32_t x, int32_t y, const DiskInfo *disk)
{
	if (frame.compact) {
		const uint32_t width = badge(x, y, 1, grade_argb(disk->grade), BACKGROUND_ARGB, grade_name(disk->grade));
		text(x + (int32_t)width + CELL_W, y, 1, TEXT_ARGB, "%s", disk->grade_reason);
		y += CELL_H;
	} else {
		badge(x, y, 3, grade_argb(disk->grade), BACKGROUND_ARGB, grade_name(disk->grade));
		y += 70;
		text(x, y, 1, TEXT_ARGB, "%s", disk->grade_reason);
		y += 40;
	}
	if (!disk->identified) {
		text(x, y, 1, BAD_ARGB, "%s", disk->error[0] ? disk->error : "No hard drive found");
		y += frame.compact ? 2 * CELL_H : 30;
		text(x, y, 1, LABEL_ARGB, "Only the internal SATA drive is supported.");
		text(x, y + CELL_H, 1, LABEL_ARGB, "Please report: github.com/belomaxorka/360Health");
	}
	return y;
}

static void draw_hdd(const UiState *ui, const DiskInfo *disk)
{
	if (frame.compact) {
		const int32_t y = hdd_verdict(frame.left, row_y(COMPACT_CONTENT_ROW), disk);
		if (disk->identified)
			hdd_fields(frame.left, y, CELL_H, 0, disk);
		return;
	}
	// The verdict and the fields end two cells before the table: a 40-character model would run into it.
	const int32_t right = frame.right;
	if (disk->identified)
		frame.right = TABLE_X - 2 * CELL_W;
	const int32_t y = hdd_verdict(MARGIN, CONTENT_Y, disk);
	if (disk->identified)
		hdd_fields(MARGIN, y, 23, 8, disk);
	frame.right = right;
	if (disk->identified)
		smart_table(TABLE_X, CONTENT_Y, 23, 24, 12, ui, disk);
}

static void draw_smart(const UiState *ui, const DiskInfo *disk)
{
	if (!disk->identified) {
		hdd_verdict(frame.left, row_y(COMPACT_CONTENT_ROW), disk);
		return;
	}
	smart_table(frame.left, row_y(COMPACT_CONTENT_ROW), CELL_H, 20, 11, ui, disk);
}

// ---- Thermals ----

// The last cells samples, oldest first, as eighth-blocks between their own lowest and highest; with label, the range
// goes on the line below.
static void sparkline(int32_t x, int32_t y, const Thermals *thermals, int sensor, int cells, bool label)
{
	static const char *const levels[8] = { "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };
	const int count = thermals->samples < (uint32_t)cells ? (int)thermals->samples : cells;
	if (count == 0)
		return;
	float values[THERMAL_HISTORY];
	float low = 1000.0f, high = -1000.0f;
	for (int i = 0; i < count; i++) {
		const uint32_t sample = thermals->samples - (uint32_t)count + (uint32_t)i;
		values[i] = thermals->history[sensor][sample % THERMAL_HISTORY];
		low = values[i] < low ? values[i] : low;
		high = values[i] > high ? values[i] : high;
	}
	// At least 4 degrees tall, so sensor noise stays small.
	if (high - low < 4.0f) {
		const float middle = (high + low) / 2.0f;
		low = middle - 2.0f;
		high = middle + 2.0f;
	}
	char line[THERMAL_HISTORY * 3 + 1];
	size_t n = 0;
	for (int i = 0; i < cells - count; i++)
		line[n++] = ' ';
	for (int i = 0; i < count; i++) {
		int level = (int)((values[i] - low) / (high - low) * 7.0f + 0.5f);
		level = level < 0 ? 0 : level > 7 ? 7 : level;
		memcpy(line + n, levels[level], 3);
		n += 3;
	}
	line[n] = 0;
	xsdk_text_draw(x, y, 1, HISTORY_ARGB, line);
	if (label)
		text(x, y + 26, 1, LABEL_ARGB, "last %d s, %.0f-%.0f " DEGREES "C", count, (double)low, (double)high);
}

static void draw_thermals_compact(const Thermals *thermals)
{
	const int32_t x = frame.left;
	int32_t y = row_y(COMPACT_CONTENT_ROW);
	const Grade overall = thermals_grade(thermals);
	const int32_t after_badge = x + (int32_t)badge(x, y, 1, grade_argb(overall), BACKGROUND_ARGB, grade_name(overall)) +
		CELL_W;
	if (!thermals->known) {
		text(after_badge, y, 1, BAD_ARGB, "The SMC gave no temperatures.");
		return;
	}
	text(after_badge, y, 1, LABEL_ARGB, "Live, every second");
	y += CELL_H;
	enum { BAR_CELLS = 32, GRAPH_CELLS = 30 };
	for (int s = 0; s < SENSORS; s++, y += 3 * CELL_H) {
		const float now = thermals->now[s];
		const uint32_t argb = grade_argb(sensor_grade(s, now));
		xsdk_text_draw(x, y, 1, TEXT_ARGB, sensor_name(s));
		text(x + 7 * CELL_W, y, 1, argb, "%5.1f" DEGREES "C", (double)now);
		temperature_bar(x + 16 * CELL_W, y, BAR_CELLS, now, argb);
		text(x, y + CELL_H, 1, LABEL_ARGB, "%.1f-%.1f", (double)thermals->min[s], (double)thermals->max[s]);
		sparkline(x + 18 * CELL_W, y + CELL_H, thermals, s, GRAPH_CELLS, false);
	}
	text(x, row_y(COMPACT_FOOTER_ROW - 1), 1, LABEL_ARGB, "Caution 80" DEGREES "C (board 60), bad 90 (board 70)");
}

static void draw_thermals(const Thermals *thermals)
{
	if (frame.compact) {
		draw_thermals_compact(thermals);
		return;
	}
	const int32_t x = MARGIN;
	int32_t y = CONTENT_Y;
	const Grade overall = thermals_grade(thermals);
	const uint32_t badge_width = badge(x, y, 2, grade_argb(overall), BACKGROUND_ARGB, grade_name(overall));
	if (!thermals->known) {
		xsdk_text_draw(x + (int32_t)badge_width + 24, y + 10, 1, BAD_ARGB, "The SMC gave no temperatures.");
		return;
	}
	text(x + (int32_t)badge_width + 24, y + 10, 1, LABEL_ARGB,
		"Live from the SMC, every second. Caution from 80 " DEGREES "C (board 60), bad from 90 (board 70).");
	y += 64;
	const int32_t bar_x = 470;
	for (int s = 0; s < SENSORS; s++, y += 104) {
		const float now = thermals->now[s];
		const uint32_t argb = grade_argb(sensor_grade(s, now));
		xsdk_text_draw(x, y + 6, 2, TEXT_ARGB, sensor_name(s));
		char reading[16];
		snprintf(reading, sizeof reading, "%.1f", (double)now);
		xsdk_text_draw(x + 120, y, 3, argb, reading);
		xsdk_text_draw(x + 120 + (int32_t)text_width(reading, 3) + 6, y + 6, 1, argb, DEGREES "C");
		text(x, y + 70, 1, LABEL_ARGB, "min %.1f   max %.1f", (double)thermals->min[s], (double)thermals->max[s]);
		temperature_bar(bar_x, y + 4, THERMAL_HISTORY, now, argb);
		sparkline(bar_x, y + 34, thermals, s, THERMAL_HISTORY, true);
	}
}

// ---- System ----

// The DVD drive as IDENTIFY PACKET DEVICE named it, beside the tray it sits behind; the report has the details when it
// didn't answer.
static int32_t dvd_fields(int32_t x, int32_t y, int32_t row, const DvdInfo *dvd)
{
	char value[64];
	dvd_model_text(dvd, value, sizeof value);
	field(x, y, dvd->identified ? TEXT_ARGB : LABEL_ARGB, "DVD drive", dvd->identified ? value : "not read");
	y += row;
	if (dvd->identified) {
		field(x, y, TEXT_ARGB, "DVD firmware", dvd->firmware[0] ? dvd->firmware : "-");
		y += row;
	}
	return y;
}

// The boot image as the CB's build names it, and DashLaunch if it runs; the report has the CB_B and any error.
static int32_t boot_fields(int32_t x, int32_t y, int32_t row, const SystemInfo *system)
{
	char value[64];
	const FlashInfo *flash = &system->flash;
	if (flash->read)
		snprintf(value, sizeof value, "%s, CB %u", boot_type_name(flash->type), flash->cb_build);
	field(x, y, flash->read ? TEXT_ARGB : LABEL_ARGB, "Boot image", flash->read ? value : "not read");
	y += row;
	const DashLaunchInfo *dashlaunch = &system->dashlaunch;
	if (dashlaunch->loaded)
		snprintf(value, sizeof value, "%u.%02u", dashlaunch->major, dashlaunch->minor);
	field(x, y, dashlaunch->loaded ? TEXT_ARGB : LABEL_ARGB, "DashLaunch", dashlaunch->loaded ? value : "not loaded");
	return y + row;
}

// A row apart, with a gap more between the kernel's, the SMC's and the session's groups on a full screen.
static void draw_system(const UiState *ui, const SystemInfo *system, uint64_t now_ms)
{
	const int32_t x = frame.left;
	int32_t y = frame.compact ? row_y(COMPACT_CONTENT_ROW) : (int32_t)CONTENT_Y;
	const int32_t row = frame.compact ? CELL_H : 28;
	// No gaps on a compact screen: with the motherboard and the DVD drive, every row of a 480-line frame is taken.
	const int32_t gap = frame.compact ? 0 : 12;
	char value[96];
	if (system->kernel_known)
		snprintf(value, sizeof value, "2.0.%u.%u", system->kernel_build, system->kernel_qfe);
	field(x, y, system->kernel_known ? TEXT_ARGB : LABEL_ARGB, "Kernel", system->kernel_known ? value : "unknown");
	y += row;
	if (system->hardware_known) {
		snprintf(value, sizeof value, "%s, %s flash", board_name(system->hardware_flags),
			flash_storage_name(system->hardware_flags));
		field(x, y, TEXT_ARGB, "Motherboard", value);
		y += row;
		snprintf(value, sizeof value, "0x%08X", (unsigned)system->hardware_flags);
		field(x, y, TEXT_ARGB, "Hardware flags", value);
		y += row;
		// The compact screen has no row to spare for these two; the report keeps them.
		if (!frame.compact) {
			snprintf(value, sizeof value, "%u", system->cpus);
			field(x, y, TEXT_ARGB, "CPU threads", value);
			y += row;
			snprintf(value, sizeof value, "0x%02X", system->pci_bridge_revision);
			field(x, y, TEXT_ARGB, "PCI bridge rev", value);
			y += row;
		}
	}
	y = boot_fields(x, y, row, system);
	y += gap;
	if (system->smc_known) {
		snprintf(value, sizeof value, "%u.%u", system->smc_major, system->smc_minor);
		field(x, y, TEXT_ARGB, "SMC version", value);
		y += row;
		snprintf(value, sizeof value, "0x%02X", system->power_on_reason);
		field(x, y, TEXT_ARGB, "Power-on reason", value);
		y += row;
		field(x, y, TEXT_ARGB, "Disc tray", tray_name(system->tray));
		y += row;
		y = dvd_fields(x, y, row, &system->dvd);
		snprintf(value, sizeof value, "%s (0x%02X)", av_pack_name(system->av_pack), system->av_pack);
		field(x, y, TEXT_ARGB, "AV cable", value);
		y += row;
		field(x, y, TEXT_ARGB, "Orientation", system->vertical ? "vertical" : "horizontal");
		y += row;
	} else {
		field(x, y, BAD_ARGB, "SMC", "not available");
		y += row;
		y = dvd_fields(x, y, row, &system->dvd);
	}
	y += gap;
	const time_t now = time(NULL);
	const struct tm *local = localtime(&now);
	if (local && local->tm_year >= 120) {
		strftime(value, sizeof value, "%Y-%m-%d %H:%M:%S", local);
		field(x, y, TEXT_ARGB, "Console time", value);
		y += row;
	}
	const uint64_t seconds = (now_ms - ui->started_ms) / 1000;
	snprintf(value, sizeof value, "%lu:%02lu", (unsigned long)(seconds / 60), (unsigned long)(seconds % 60));
	field(x, y, TEXT_ARGB, "360Health running", value);
}

void ui_draw(uint32_t width, uint32_t height, const UiState *ui, const SystemInfo *system, const Thermals *thermals,
	const DiskInfo *disk, uint64_t now_ms)
{
	frame.compact = ui->compact;
	if (frame.compact) {
		frame.left = (int32_t)width / 10;
		frame.top = (int32_t)height / 10;
		frame.value_column = 18;
	} else {
		frame.left = MARGIN;
		frame.top = 34;
		frame.value_column = 18;
	}
	frame.right = (int32_t)width - frame.left;
	frame.bottom = (int32_t)height - frame.top;

	draw_header(ui, thermals, disk);
	switch (ui->tab) {
	case TAB_HDD: draw_hdd(ui, disk); break;
	case TAB_SMART: draw_smart(ui, disk); break;
	case TAB_THERMALS: draw_thermals(thermals); break;
	default: draw_system(ui, system, now_ms); break;
	}
	draw_footer(ui, now_ms);
}
