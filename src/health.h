// health.h: what 360Health reads, how it grades it, and the screens and report that show it.
#ifndef HEALTH_H
#define HEALTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// APP_VERSION, defined in main.c, where CI reads it.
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

// ---- DVD drive (ATA IDENTIFY PACKET DEVICE, read once) ----

typedef struct {
	bool identified; // IDENTIFY PACKET DEVICE answered with ATAPI data
	const char *path; // "handle" or "object": how the drive was reached
	// As the drive gives them, trimmed; never its serial.
	char model[41], firmware[9];
	uint8_t device_type; // IDENTIFY PACKET word 0, bits 12-8: 05h for CD/DVD
	char error[96];
} DvdInfo;

// Reads the drive on a worker thread and waits for it a bounded time, so a drive that never answers can't hang the
// app (dvd.c).
void dvd_read(DvdInfo *info);
// "Lite-On DG-16D5S" for a drive the app knows, else the model as the drive gave it; "-" if none.
void dvd_model_text(const DvdInfo *dvd, char *out, size_t out_bytes);

// ---- Boot image (the flash header and the CB's header, read once) ----

// How the boot image gets unsigned code running, as DashLaunch names it from the CB's build, plus RGH3, which
// DashLaunch doesn't know: its CB_B is RGH3's own small loader, build 15432 (console A, run 20). Glitch2 covers RGH1.2,
// RGH2 and S-RGH alike: they differ in the glitch chip and the SMC image, not in the CB.
typedef enum {
	BOOT_UNKNOWN,
	BOOT_JTAG,
	BOOT_GLITCH, // RGH1, fat boards
	BOOT_GLITCH2, // RGH1.2 / RGH2 / S-RGH
	BOOT_GLITCH2M, // a devkit (manufacturing) CB
	BOOT_RGH3, // chipless: the SMC does the glitch
} BootType;

typedef struct {
	bool read; // the flash header and the CB_A's header were read and parsed
	uint16_t cb_build, cb_flags;
	uint16_t cbb_build; // 0 if the image has no CB_B or it couldn't be read
	BootType type;
	char error[96];
} FlashInfo;

// Opens \Device\Flash read-only and reads only the header and the CB headers (flash.c, fenced by flash_parse.c).
void flash_read(FlashInfo *flash);
// "JTAG", "Glitch (RGH1)", "Glitch2 (RGH1.2/2)", "Glitch2m (devkit CB)", "RGH3" or "unknown".
const char *boot_type_name(BootType type);
// The boot flash from XboxHardwareInfo->Flags bit 17 (DashLaunch's IS_MMC_DEVICE): "eMMC" (Corona 4 GB) or "NAND".
const char *flash_storage_name(uint32_t hardware_flags);

// DashLaunch's resident plugin, launch.xex, if loaded: its exported version block (ordinal 1, ldat).
typedef struct {
	bool loaded;
	uint16_t major, minor, target_kernel, svn;
} DashLaunchInfo;

void dashlaunch_read(DashLaunchInfo *dashlaunch);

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
	FlashInfo flash; // by flash_read
	DashLaunchInfo dashlaunch; // by dashlaunch_read
	DvdInfo dvd; // read after the rest, by dvd_read
} SystemInfo;

void system_read(SystemInfo *info);
// The only SMC commands ever sent: queries (smc_parse.c).
enum { SMC_READ_COMMANDS = 8 };
extern const uint8_t smc_read_commands[SMC_READ_COMMANDS];
bool smc_allowed(uint8_t command);
// The SMC's part of it (smc.c).
void smc_read_system(SystemInfo *info);
// Reads again what can change while 360Health runs, the tray and the orientation; true if either did.
bool smc_poll_live(SystemInfo *info);
// Logs how many SMC queries ran and how long they took.
void smc_log_stats(void);
const char *tray_name(uint8_t tray);
// The motherboard the kernel names in XboxHardwareInfo->Flags bits 31..28: "Xenon" to "Winchester", or "unknown".
const char *board_name(uint32_t hardware_flags);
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
// Adds an SMC 0x07 reply to the readings (smc_parse.c); false, and a failure counted, if it is no reading.
bool thermals_add(Thermals *thermals, const uint8_t reply[16]);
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

typedef enum {
	DRIVE_TYPE_UNKNOWN,
	DRIVE_TYPE_HDD,
	DRIVE_TYPE_SSD,
} DriveType;

// Where a derived value came from: the ATA Device Statistics log, or a vendor SMART attribute (approximate).
typedef enum {
	SOURCE_NONE,
	SOURCE_DEVICE_STATISTICS,
	SOURCE_ATTRIBUTE,
	// Only the attribute's raw number: its unit is not known for this model.
	SOURCE_ATTRIBUTE_RAW,
} ValueSource;

enum { DEVSTAT_MAX_PAGES = 32 };

// What the ATA Device Statistics log (ACS-3 A.5, log address 04h) gave; each value only if supported and valid.
typedef struct {
	bool read; // the log directory listed it and page 0 was read
	uint8_t log_pages; // pages at log address 04h, from the SMART log directory
	uint8_t pages[DEVSTAT_MAX_PAGES]; // page 0's list of supported pages
	int page_count;
	bool have_hours, have_written, have_read;
	uint32_t power_on_hours;
	uint64_t sectors_written, sectors_read; // logical sectors
	bool have_temperature, have_highest, have_lowest;
	int8_t temperature, highest, lowest; // degrees C, lifetime highest / lowest
	bool have_used;
	uint8_t percent_used; // Percentage Used Endurance Indicator, may exceed 100 (255 = above 254)
	char note[64]; // why it stopped short, if it did
} DeviceStatistics;

typedef struct {
	bool identified;
	const char *path; // "handle" or "object": how the drive was reached
	char model[41], serial[21], firmware[9];
	uint64_t sectors;
	uint32_t logical_sector_bytes;
	DriveType type;
	uint16_t rpm; // IDENTIFY word 217, for a rotating drive
	bool trim;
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
	// The temperature or its range came from the Device Statistics log, as SMART had none.
	bool temperature_from_log, temperature_range_from_log;
	DeviceStatistics devstat;
	// Life used, in percent, and data written, in bytes (or the raw attribute value), with their sources.
	bool have_wear;
	uint16_t wear_percent;
	ValueSource wear_source;
	uint8_t wear_attribute;
	ValueSource written_source;
	uint64_t written_bytes, written_raw;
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
// "SSD (TRIM)", "HDD, 5400 rpm" or "unknown".
void disk_type_text(const DiskInfo *disk, char *out, size_t out_bytes);
// Life used with its source, e.g. "3%  (Device Statistics)" or "1%  (approx., attribute B1)"; "-" if unknown.
void disk_wear_text(const DiskInfo *disk, char *out, size_t out_bytes);
// Data written with its source, e.g. "230.4 GB  (Device Statistics)"; "-" if unknown.
void disk_written_text(const DiskInfo *disk, char *out, size_t out_bytes);
// Power-on hours from attribute 09, else from the Device Statistics log; false if neither has them.
bool disk_power_on_hours(const DiskInfo *disk, uint32_t *hours);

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
	bool status_caution; // amber: a notice, neither a success nor a failure
	uint64_t status_until_ms;
	uint64_t started_ms;
} UiState;

// The compact layout for any output smaller than 1280x720.
bool ui_wants_compact(uint32_t width, uint32_t height);
// Whether the layout has this tab, the tab the SMART table scrolls on, and the rows it shows at once.
bool ui_tab_shown(const UiState *ui, int tab);
int ui_scroll_tab(const UiState *ui);
int ui_smart_rows(const UiState *ui);

// Queues one frame of text for the current tab; the target is set, the resolve is the caller's.
void ui_draw(uint32_t width, uint32_t height, const UiState *ui, const SystemInfo *system, const Thermals *thermals,
	const DiskInfo *disk, uint64_t now_ms);

// ---- Report export ----

// Writes a text report beside the .xex; message gets what to show on screen, saved or not.
// The screenshot build's Y: saves the frame resolved at address as a BMP beside the .xex (capture.c).
bool capture_frame(uint32_t address, uint32_t width, uint32_t height, char *message, size_t message_bytes);

bool report_export(const SystemInfo *system, const Thermals *thermals, const DiskInfo *disk, char *message,
	size_t message_bytes);
// The report's text into file, stamped with stamp (the console time, or "unknown").
void report_write(FILE *file, const char *stamp, const SystemInfo *system, const Thermals *thermals,
	const DiskInfo *disk);
// The serial as reports show it: all but its last four characters as '*'.
void report_masked_serial(const char *serial, char *out, size_t out_bytes);

#endif
