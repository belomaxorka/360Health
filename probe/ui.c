// The three tabs, drawn as text only: the font's block and box glyphs make the badges, bars and graphs.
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
	MARGIN = 64,
	CELL_W = XSDK_TEXT_CELL_WIDTH,
	CELL_H = XSDK_TEXT_CELL_HEIGHT,
	CONTENT_Y = 146,
	FOOTER_Y = 640,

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

static void text(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *format, ...)
	__attribute__((format(printf, 5, 6)));

static void text(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof line, format, args);
	va_end(args);
	xsdk_text_draw(x, y, scale, argb, line);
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

static void rule(int32_t y, uint32_t width)
{
	char line[128 * 3 + 1];
	repeat(line, sizeof line, RULE, (int)((width - 2 * MARGIN) / CELL_W));
	xsdk_text_draw(MARGIN, y, 1, DIM_ARGB, line);
}

// A label and its value, the value at a fixed column.
static void field(int32_t x, int32_t y, uint32_t value_argb, const char *label, const char *value)
{
	xsdk_text_draw(x, y, 1, LABEL_ARGB, label);
	xsdk_text_draw(x + 18 * CELL_W, y, 1, value_argb, value);
}

// ---- Header, tabs and footer ----

static Grade tab_grade(int tab, const Thermals *thermals, const DiskInfo *disk)
{
	switch (tab) {
	case TAB_HDD: return disk->grade;
	case TAB_THERMALS: return thermals_grade(thermals);
	default: return GRADE_UNKNOWN;
	}
}

static void draw_header(uint32_t width, const UiState *ui, const Thermals *thermals, const DiskInfo *disk)
{
	xsdk_text_draw(MARGIN, 34, 2, ACCENT_ARGB, "360Health");
	text(MARGIN + (int32_t)text_width("360Health", 2) + 14, 52, 1, LABEL_ARGB, "%s", app_version);

	const Grade overall = grade_worst(disk->grade, thermals_grade(thermals));
	const char *name = grade_name(overall);
	const uint32_t badge_width = (uint32_t)(strlen(name) + 2) * CELL_W * 2;
	const int32_t badge_x = (int32_t)(width - MARGIN - badge_width);
	badge(badge_x, 34, 2, grade_argb(overall), BACKGROUND_ARGB, name);
	xsdk_text_draw(badge_x - (int32_t)text_width("Console health", 1) - 16, 52, 1, LABEL_ARGB, "Console health");

	static const char *const names[TABS] = { "HDD", "Thermals", "System" };
	int32_t x = MARGIN;
	for (int tab = 0; tab < TABS; tab++) {
		const bool selected = tab == ui->tab;
		x += (int32_t)badge(x, 96, 1, selected ? ACCENT_ARGB : TAB_ARGB, selected ? BACKGROUND_ARGB : LABEL_ARGB,
			names[tab]);
		const Grade grade = tab_grade(tab, thermals, disk);
		if (grade != GRADE_UNKNOWN || tab != TAB_SYSTEM)
			xsdk_text_draw(x + 6, 96, 1, grade_argb(grade), DOT);
		x += 3 * CELL_W;
	}
	rule(124, width);
}

static void draw_footer(uint32_t width, const UiState *ui, uint64_t now_ms)
{
	rule(FOOTER_Y, width);
	const char *hints = ui->tab == TAB_HDD
		? "LB/RB Tab    ↑↓ Scroll    X Save report    B Exit"
		: "LB/RB Tab    X Save report    B Exit";
	xsdk_text_draw(MARGIN, FOOTER_Y + 16, 1, LABEL_ARGB, hints);
	if (ui->status[0] && now_ms < ui->status_until_ms)
		xsdk_text_draw((int32_t)(width - MARGIN - text_width(ui->status, 1)), FOOTER_Y + 16, 1,
			ui->status_ok ? GOOD_ARGB : BAD_ARGB, ui->status);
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

static void draw_hdd(const UiState *ui, const DiskInfo *disk)
{
	const int32_t x = MARGIN;
	int32_t y = CONTENT_Y;
	badge(x, y, 3, grade_argb(disk->grade), BACKGROUND_ARGB, grade_name(disk->grade));
	y += 70;
	xsdk_text_draw(x, y, 1, TEXT_ARGB, disk->grade_reason);
	y += 40;
	if (!disk->identified) {
		xsdk_text_draw(x, y, 1, BAD_ARGB, disk->error[0] ? disk->error : "No hard drive found");
		y += 30;
		xsdk_text_draw(x, y, 1, LABEL_ARGB, "Only the internal SATA drive is supported. Please report your console:\n"
						    "github.com/belomaxorka/360Health/issues");
		return;
	}
	char value[96];
	const int32_t row = 26;
	field(x, y, TEXT_ARGB, "Model", disk->model);
	y += row;
	field(x, y, TEXT_ARGB, "Serial", disk->serial);
	y += row;
	field(x, y, TEXT_ARGB, "Firmware", disk->firmware);
	y += row;
	snprintf(value, sizeof value, "%.1f GB", (double)disk->sectors * 512.0 / 1e9);
	field(x, y, TEXT_ARGB, "Capacity", value);
	y += row;
	snprintf(value, sizeof value, "%s, %s", disk->smart_supported ? "supported" : "not supported",
		disk->smart_enabled ? "enabled" : "disabled");
	field(x, y, disk->smart_enabled ? TEXT_ARGB : CAUTION_ARGB, "SMART", value);
	y += row;
	const Grade self_check = disk->smart_status == SMART_STATUS_PASSED ? GRADE_GOOD
		: disk->smart_status == SMART_STATUS_FAILING			  ? GRADE_BAD
										  : GRADE_UNKNOWN;
	field(x, y, grade_argb(self_check), "Drive self-check", smart_status_name(disk->smart_status));
	y += row;
	if (disk->have_temperature) {
		snprintf(value, sizeof value, "%u " DEGREES "C  (lifetime %u-%u)", disk->temperature, disk->temperature_min,
			disk->temperature_max);
		field(x, y, TEXT_ARGB, "Temperature", value);
	} else {
		field(x, y, LABEL_ARGB, "Temperature", "-");
	}
	y += row;
	const SmartAttribute *hours = smart_find(disk, 0x09);
	if (hours) {
		const uint32_t h = (uint32_t)hours->raw;
		snprintf(value, sizeof value, "%lu h (%.1f days)", (unsigned long)h, (double)h / 24.0);
		field(x, y, TEXT_ARGB, "Power-on time", value);
	} else {
		field(x, y, LABEL_ARGB, "Power-on time", "-");
	}
	y += row;
	const SmartAttribute *cycles = smart_find(disk, 0x0C);
	snprintf(value, sizeof value, "%lu", cycles ? (unsigned long)(uint32_t)cycles->raw : 0ul);
	field(x, y, cycles ? TEXT_ARGB : LABEL_ARGB, "Power cycles", cycles ? value : "-");
	y += row + 10;
	counter_field(x, y, disk, "Reallocated", 0x05);
	y += row;
	counter_field(x, y, disk, "Pending", 0xC5);
	y += row;
	counter_field(x, y, disk, "Uncorrectable", 0xC6);
	y += row;
	counter_field(x, y, disk, "CRC errors", 0xC7);

	// The SMART table on the right.
	const int32_t tx = 620;
	int32_t ty = CONTENT_Y;
	if (!disk->have_smart) {
		xsdk_text_draw(tx, ty, 1, LABEL_ARGB, "SMART data not available");
		return;
	}
	xsdk_text_draw(tx, ty, 1, LABEL_ARGB, "ID  Attribute                 Cur Wst Thr          Raw");
	ty += 30;
	for (int i = ui->smart_scroll; i < disk->attribute_count && i < ui->smart_scroll + UI_SMART_ROWS; i++) {
		const SmartAttribute *a = &disk->attributes[i];
		char raw[32];
		smart_raw_text(a, raw, sizeof raw);
		text(tx, ty, 1, a->grade == GRADE_GOOD ? TEXT_ARGB : grade_argb(a->grade), "%02X  %-24.24s  %3u %3u %3u %12s",
			a->id, smart_name(a->id), a->value, a->worst, a->threshold, raw);
		ty += 23;
	}
	if (disk->attribute_count > UI_SMART_ROWS) {
		const int last = ui->smart_scroll + UI_SMART_ROWS < disk->attribute_count ? ui->smart_scroll + UI_SMART_ROWS
											     : disk->attribute_count;
		text(tx, ty + 4, 1, LABEL_ARGB, "%s%s rows %d-%d of %d", ui->smart_scroll > 0 ? "▲" : " ",
			last < disk->attribute_count ? "▼" : " ", ui->smart_scroll + 1, last, disk->attribute_count);
	}
}

// ---- Thermals ----

// The last count samples, oldest first, as eighth-blocks between their own lowest and highest.
static void sparkline(int32_t x, int32_t y, const Thermals *thermals, int sensor)
{
	static const char *const levels[8] = { "▁", "▂", "▃", "▄", "▅", "▆", "▇",
		"█" };
	const int count = thermals->samples < THERMAL_HISTORY ? (int)thermals->samples : THERMAL_HISTORY;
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
	for (int i = 0; i < THERMAL_HISTORY - count; i++)
		line[n++] = ' ';
	for (int i = 0; i < count; i++) {
		int level = (int)((values[i] - low) / (high - low) * 7.0f + 0.5f);
		level = level < 0 ? 0 : level > 7 ? 7 : level;
		memcpy(line + n, levels[level], 3);
		n += 3;
	}
	line[n] = 0;
	xsdk_text_draw(x, y, 1, HISTORY_ARGB, line);
	text(x, y + 26, 1, LABEL_ARGB, "last %d s, %.0f-%.0f " DEGREES "C", count, (double)low, (double)high);
}

static void draw_thermals(const Thermals *thermals)
{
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
	enum { BAR_CELLS = THERMAL_HISTORY, BAR_FROM = 20, BAR_TO = 100 };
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

		// 20 to 100 C across the bar.
		int filled = (int)((now - BAR_FROM) / (BAR_TO - BAR_FROM) * BAR_CELLS + 0.5f);
		filled = filled < 0 ? 0 : filled > BAR_CELLS ? BAR_CELLS : filled;
		char bar[BAR_CELLS * 3 + 1];
		repeat(bar, sizeof bar, BLOCK, filled);
		xsdk_text_draw(bar_x, y + 4, 1, argb, bar);
		repeat(bar, sizeof bar, SHADE, BAR_CELLS - filled);
		xsdk_text_draw(bar_x + filled * CELL_W, y + 4, 1, DIM_ARGB, bar);
		sparkline(bar_x, y + 34, thermals, s);
	}
}

// ---- System ----

static void draw_system(const UiState *ui, const SystemInfo *system, uint64_t now_ms)
{
	const int32_t x = MARGIN;
	int32_t y = CONTENT_Y;
	const int32_t row = 28;
	char value[96];
	if (system->kernel_known)
		snprintf(value, sizeof value, "2.0.%u.%u", system->kernel_build, system->kernel_qfe);
	field(x, y, system->kernel_known ? TEXT_ARGB : LABEL_ARGB, "Kernel", system->kernel_known ? value : "unknown");
	y += row;
	if (system->hardware_known) {
		snprintf(value, sizeof value, "0x%08X", (unsigned)system->hardware_flags);
		field(x, y, TEXT_ARGB, "Hardware flags", value);
		y += row;
		snprintf(value, sizeof value, "%u", system->cpus);
		field(x, y, TEXT_ARGB, "CPU threads", value);
		y += row;
		snprintf(value, sizeof value, "0x%02X", system->pci_bridge_revision);
		field(x, y, TEXT_ARGB, "PCI bridge rev", value);
		y += row;
	}
	y += 12;
	if (system->smc_known) {
		snprintf(value, sizeof value, "%u.%u", system->smc_major, system->smc_minor);
		field(x, y, TEXT_ARGB, "SMC version", value);
		y += row;
		snprintf(value, sizeof value, "0x%02X", system->power_on_reason);
		field(x, y, TEXT_ARGB, "Power-on reason", value);
		y += row;
		field(x, y, TEXT_ARGB, "Disc tray", tray_name(system->tray));
		y += row;
		snprintf(value, sizeof value, "%s (0x%02X)", av_pack_name(system->av_pack), system->av_pack);
		field(x, y, TEXT_ARGB, "AV cable", value);
		y += row;
		field(x, y, TEXT_ARGB, "Orientation", system->vertical ? "vertical" : "horizontal");
		y += row;
	} else {
		field(x, y, BAD_ARGB, "SMC", "not available");
		y += row;
	}
	y += 12;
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
	(void)height;
	draw_header(width, ui, thermals, disk);
	switch (ui->tab) {
	case TAB_HDD: draw_hdd(ui, disk); break;
	case TAB_THERMALS: draw_thermals(thermals); break;
	default: draw_system(ui, system, now_ms); break;
	}
	draw_footer(width, ui, now_ms);
}
