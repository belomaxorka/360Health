// health.h: what 360Health reads, how it grades it, and the screens and report that show it.
#ifndef HEALTH_H
#define HEALTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// PROBE_VERSION, defined in main.c, where CI reads it.
extern const char app_version[];

typedef enum {
	GRADE_UNKNOWN,
	GRADE_GOOD,
	GRADE_CAUTION,
	GRADE_BAD,
} Grade;

const char *grade_name(Grade grade);
// The worse of two grades; unknown counts as nothing known, not as good.
Grade grade_worst(Grade a, Grade b);

// ---- System (kernel exports and SMC queries, read once) ----

typedef struct {
	bool kernel_known;
	uint16_t kernel_major, kernel_minor, kernel_build, kernel_qfe;
	bool hardware_known;
	uint32_t hardware_flags;
	uint8_t cpus, pci_bridge_revision;
	bool smc_known;
	uint8_t smc_major, smc_minor;
	uint8_t power_on_reason;
	uint8_t tray; // 0 open, 1 unknown, 2 closed, 3 opening, 4 closing
	uint8_t av_pack;
	bool vertical;
} SystemInfo;

void system_read(SystemInfo *info);
// The SMC's part of it (smc.c).
void smc_read_system(SystemInfo *info);
// Reads again what can change while 360Health runs, the tray and the orientation; true if either did.
bool smc_poll_live(SystemInfo *info);
// Logs how many SMC queries ran and how long they took.
void smc_log_stats(void);
const char *tray_name(uint8_t tray);
const char *av_pack_name(uint8_t value);

// ---- Thermals (SMC 0x07, read once a second) ----

enum {
	SENSOR_CPU,
	SENSOR_GPU,
	SENSOR_EDRAM,
	SENSOR_BOARD,
	SENSORS,
	// Seconds of history the Thermals tab draws.
	THERMAL_HISTORY = 60,
};

typedef struct {
	bool known;
	float now[SENSORS], min[SENSORS], max[SENSORS];
	// A ring of one sample a second; history[s][(next - 1) % THERMAL_HISTORY] is the newest.
	float history[SENSORS][THERMAL_HISTORY];
	uint32_t samples;
	uint32_t failures;
} Thermals;

const char *sensor_name(int sensor);
// Reads the four temperatures and adds them to the history; false if the SMC gave nothing usable.
bool thermals_sample(Thermals *thermals);
Grade sensor_grade(int sensor, float celsius);
Grade thermals_grade(const Thermals *thermals);

// ---- Hard drive (ATA IDENTIFY and SMART, read once) ----

enum { SMART_MAX_ATTRIBUTES = 30 };

typedef struct {
	uint8_t id;
	uint8_t value, worst, threshold;
	uint8_t raw_bytes[6];
	uint64_t raw;
	Grade grade;
} SmartAttribute;

typedef enum {
	SMART_STATUS_UNKNOWN,
	SMART_STATUS_PASSED,
	SMART_STATUS_FAILING,
} SmartStatus;

typedef struct {
	bool identified;
	const char *path; // "handle" or "object": how the drive was reached
	char model[41], serial[21], firmware[9];
	uint64_t sectors;
	bool smart_supported, smart_enabled;
	SmartStatus smart_status;
	bool have_smart, have_thresholds;
	SmartAttribute attributes[SMART_MAX_ATTRIBUTES];
	int attribute_count;
	bool have_temperature;
	uint8_t temperature;
	// Some drives (Samsung SSDs) keep no lifetime range.
	bool have_temperature_range;
	uint8_t temperature_min, temperature_max;
	Grade grade;
	char grade_reason[96];
	char error[96];
} DiskInfo;

void disk_read(DiskInfo *disk);
const char *smart_name(uint8_t id);
const char *smart_status_name(SmartStatus status);
// The raw value as text: temperatures as "37 C (27-54)", the rest as a number.
void smart_raw_text(const SmartAttribute *attribute, char *out, size_t out_bytes);
// The attribute with this id, or NULL.
const SmartAttribute *smart_find(const DiskInfo *disk, uint8_t id);

// ---- Diagnostics ----

// Lists \Device and \Device\Harddisk0 into the log. Uses unconfirmed prototypes, so it runs only on request.
void devices_log(void);

// ---- Screens ----

enum {
	TAB_HDD,
	// Only in the compact layout: the full one has the table on the HDD tab.
	TAB_SMART,
	TAB_THERMALS,
	TAB_SYSTEM,
	TABS,
};

typedef struct {
	// The compact layout, for outputs below 1280x720 (composite's 640x480).
	bool compact;
	int tab;
	int smart_scroll; // first SMART row shown
	char status[128]; // the last export's outcome, shown until status_until_ms
	bool status_ok;
	uint64_t status_until_ms;
	uint64_t started_ms;
} UiState;

// Whether the layout has this tab, the tab the SMART table scrolls on, and the rows it shows at once.
bool ui_tab_shown(const UiState *ui, int tab);
int ui_scroll_tab(const UiState *ui);
int ui_smart_rows(const UiState *ui);

// Queues one frame of text for the current tab; the target is set, the resolve is the caller's.
void ui_draw(uint32_t width, uint32_t height, const UiState *ui, const SystemInfo *system, const Thermals *thermals,
	const DiskInfo *disk, uint64_t now_ms);

// ---- Report export ----

// Writes a text report beside the .xex; message gets what to show on screen, saved or not.
bool report_export(const SystemInfo *system, const Thermals *thermals, const DiskInfo *disk, char *message,
	size_t message_bytes);

#endif
