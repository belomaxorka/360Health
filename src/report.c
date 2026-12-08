// The text report X writes beside the .xex, to read on a PC or attach to an issue.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "flash_parse.h"
#include "health.h"
#include "hlog.h"

// The serial goes into reports people post, so only its last four characters do.
void report_masked_serial(const char *serial, char *out, size_t out_bytes)
{
	const size_t length = strlen(serial);
	const size_t shown = length < 4 ? length : 4;
	size_t n = 0;
	for (size_t i = 0; i < length - shown && n + 1 < out_bytes; i++)
		out[n++] = '*';
	snprintf(out + n, out_bytes - n, "%s", serial + length - shown);
}

static void write_system(FILE *file, const SystemInfo *system)
{
	fprintf(file, "[System]\n");
	if (system->kernel_known)
		fprintf(file, "Kernel:            2.0.%u.%u\n", system->kernel_build, system->kernel_qfe);
	else
		fprintf(file, "Kernel:            unknown\n");
	if (system->hardware_known) {
		fprintf(file, "Motherboard:       %s\n", board_name(system->hardware_flags));
		fprintf(file, "Hardware flags:    0x%08X (%u CPU threads, PCI bridge rev 0x%02X)\n",
			(unsigned)system->hardware_flags, system->cpus, system->pci_bridge_revision);
		fprintf(file, "Boot flash:        %s\n", flash_storage_name(system->hardware_flags));
	}
	const FlashInfo *flash = &system->flash;
	if (flash->read) {
		fprintf(file, "Boot image:        %s\n", boot_type_name(flash->type));
		fprintf(file, "Bootloader:        CB %u", flash->cb_build);
		if (flash->cbb_build)
			fprintf(file, " + CB_B %u", flash->cbb_build);
		fprintf(file, " (flags 0x%04X, built for %s)\n", flash->cb_flags, flash_cb_board(flash->cb_build));
	} else {
		fprintf(file, "Boot image:        not read\n");
	}
	if (flash->error[0])
		fprintf(file, "Flash error:       %s\n", flash->error);
	const DashLaunchInfo *dashlaunch = &system->dashlaunch;
	if (dashlaunch->loaded) {
		fprintf(file, "DashLaunch:        %u.%02u (", dashlaunch->major, dashlaunch->minor);
		if (dashlaunch->svn)
			fprintf(file, "build %u, ", dashlaunch->svn);
		fprintf(file, "patches for kernel %u)\n", dashlaunch->target_kernel);
	} else
		fprintf(file, "DashLaunch:        not loaded\n");
	if (system->smc_known) {
		fprintf(file, "SMC version:       %u.%u\n", system->smc_major, system->smc_minor);
		fprintf(file, "Power-on reason:   0x%02X\n", system->power_on_reason);
		fprintf(file, "Tray:              %s\n", tray_name(system->tray));
		fprintf(file, "AV pack:           0x%02X (%s)\n", system->av_pack, av_pack_name(system->av_pack));
		fprintf(file, "Orientation:       %s\n", system->vertical ? "vertical" : "horizontal");
	} else {
		fprintf(file, "SMC:               not available\n");
	}
	fprintf(file, "\n");
}

// What the drive answered, or why it didn't; never its serial.
static void write_dvd(FILE *file, const DvdInfo *dvd)
{
	fprintf(file, "[DVD drive]\n");
	if (dvd->identified) {
		char model[64];
		dvd_model_text(dvd, model, sizeof model);
		fprintf(file, "Model:             %s\n", model);
		fprintf(file, "Drive says:        \"%s\" (type 0x%02X, via %s)\n", dvd->model, dvd->device_type,
			dvd->path ? dvd->path : "?");
		fprintf(file, "Firmware:          %s\n", dvd->firmware[0] ? dvd->firmware : "-");
	} else {
		fprintf(file, "Model:             not read\n");
	}
	if (dvd->error[0])
		fprintf(file, "Error:             %s\n", dvd->error);
	fprintf(file, "Custom firmware:   not detectable with read-only commands (by design)\n\n");
}

static void write_thermals(FILE *file, const Thermals *thermals)
{
	fprintf(file, "[Thermals]  %s\n", grade_name(thermals_grade(thermals)));
	if (!thermals->known) {
		fprintf(file, "No temperature readings from the SMC.\n\n");
		return;
	}
	fprintf(file, "Sensor     Now     Min     Max   (C; min / max over %lu readings, one a second)\n",
		(unsigned long)thermals->samples);
	for (int s = 0; s < SENSORS; s++)
		fprintf(file, "%-8s %5.1f   %5.1f   %5.1f   %s\n", sensor_name(s), (double)thermals->now[s],
			(double)thermals->min[s], (double)thermals->max[s], grade_name(sensor_grade(s, thermals->now[s])));
	fprintf(file, "\n");
}

// What the ATA Device Statistics log gave, raw, to compare with the SMART attributes.
static void write_device_statistics(FILE *file, const DiskInfo *disk)
{
	const DeviceStatistics *stats = &disk->devstat;
	if (!stats->read) {
		fprintf(file, "Device Statistics: %s\n", stats->note[0] ? stats->note : "not read");
		return;
	}
	fprintf(file, "Device Statistics: pages");
	for (int i = 0; i < stats->page_count; i++)
		fprintf(file, " %02X", stats->pages[i]);
	fprintf(file, " (log of %u pages)%s%s\n", stats->log_pages, stats->note[0] ? "; " : "", stats->note);
	if (stats->have_hours)
		fprintf(file, "  Power-on hours:          %lu\n", (unsigned long)stats->power_on_hours);
	if (stats->have_written)
		fprintf(file, "  Logical sectors written: %llu\n", (unsigned long long)stats->sectors_written);
	if (stats->have_read)
		fprintf(file, "  Logical sectors read:    %llu\n", (unsigned long long)stats->sectors_read);
	if (stats->have_temperature)
		fprintf(file, "  Temperature:             %d C\n", stats->temperature);
	if (stats->have_highest && stats->have_lowest)
		fprintf(file, "  Lifetime temperature:    %d to %d C\n", stats->lowest, stats->highest);
	if (stats->have_used)
		fprintf(file, "  Percentage used:         %u%%\n", stats->percent_used);
}

static void write_disk(FILE *file, const DiskInfo *disk)
{
	fprintf(file, "[Hard drive]  %s\n", grade_name(disk->grade));
	if (!disk->identified) {
		fprintf(file, "%s\n\n", disk->error[0] ? disk->error : "No hard drive found.");
		return;
	}
	char serial[sizeof disk->serial];
	report_masked_serial(disk->serial, serial, sizeof serial);
	fprintf(file, "Model:             %s\n", disk->model);
	fprintf(file, "Serial:            %s (masked)\n", serial);
	fprintf(file, "Firmware:          %s\n", disk->firmware);
	fprintf(file, "Capacity:          %.1f GB (%llu sectors)\n", (double)disk->sectors * 512.0 / 1e9,
		(unsigned long long)disk->sectors);
	fprintf(file, "SMART:             %s, %s\n", disk->smart_supported ? "supported" : "not supported",
		disk->smart_enabled ? "enabled" : "disabled");
	fprintf(file, "Drive self-status: %s\n", smart_status_name(disk->smart_status));
	fprintf(file, "Health:            %s (%s)\n", grade_name(disk->grade), disk->grade_reason);
	char value[64];
	disk_type_text(disk, value, sizeof value);
	fprintf(file, "Type:              %s\n", value);
	const char *temperature_source = disk->temperature_from_log ? ", Device Statistics" : "";
	const char *range_source = disk->temperature_range_from_log ? ", range from Device Statistics" : "";
	if (disk->have_temperature_range)
		fprintf(file, "Temperature:       %u C (lifetime min %u, max %u%s%s)\n", disk->temperature,
			disk->temperature_min, disk->temperature_max, temperature_source, range_source);
	else if (disk->have_temperature)
		fprintf(file, "Temperature:       %u C%s\n", disk->temperature,
			disk->temperature_from_log ? " (Device Statistics)" : "");
	uint32_t hours;
	if (disk_power_on_hours(disk, &hours))
		fprintf(file, "Power-on time:     %lu h%s\n", (unsigned long)hours,
			smart_find(disk, 0x09) ? "" : " (Device Statistics)");
	disk_wear_text(disk, value, sizeof value);
	fprintf(file, "Life used:         %s\n", value);
	disk_written_text(disk, value, sizeof value);
	fprintf(file, "Data written:      %s\n", value);
	write_device_statistics(file, disk);
	if (!disk->have_smart) {
		fprintf(file, "\n");
		return;
	}
	fprintf(file, "\nID  Attribute                    Cur  Wst  Thr  Raw              State\n");
	for (int i = 0; i < disk->attribute_count; i++) {
		const SmartAttribute *a = &disk->attributes[i];
		char raw[32];
		smart_raw_text(a, raw, sizeof raw);
		fprintf(file, "%02X  %-27s  %3u  %3u  %3u  %-15s  %s\n", a->id, smart_name(a->id), a->value, a->worst,
			a->threshold, raw, grade_name(a->grade));
	}
	fprintf(file, "\n");
}

// The last run's end, from the hang trail, and whether this run keeps a log: the report is what users attach, and a
// hang can only show up here, on the run after it.
static void write_diagnostics(FILE *file)
{
	const char *const last_step = hlog_last_run_step();
	fprintf(file, "[Diagnostics]\n");
	if (last_step[0])
		fprintf(file, "Last run:          did not exit normally; stopped at: %s\n", last_step);
	else
		fprintf(file, "Last run:          exited normally (or no trail)\n");
	fprintf(file, "Diagnostic log:    %s\n\n",
		hlog_level == HLOG_OFF ? "off (put debug.txt beside the .xex to keep 360Health.log)" :
		hlog_level == HLOG_DUMP ? "on, debug build" : "on (debug.txt)");
}

void report_write(FILE *file, const char *stamp, const SystemInfo *system, const Thermals *thermals,
	const DiskInfo *disk)
{
	const Grade overall = grade_worst(disk->grade, thermals_grade(thermals));
	fprintf(file, "360Health %s report\n", app_version);
	fprintf(file, "Saved:             %s (console time)\n", stamp);
	fprintf(file, "Overall:           %s\n\n", grade_name(overall));
	write_disk(file, disk);
	write_thermals(file, thermals);
	write_system(file, system);
	write_dvd(file, &system->dvd);
	write_diagnostics(file);
	fprintf(file, "Grades: HDD by SMART thresholds and sector counters (as CrystalDiskInfo) and, for an SSD, life used\n"
		      "(caution from 90%%, bad from 100%%); temperatures by rules of thumb, CPU/GPU/EDRAM caution from 80 C,\n"
		      "bad from 90 C, board 60 C / 70 C. \"approx.\" values come from vendor SMART attributes, not the ATA\n"
		      "Device Statistics log.\n"
		      "https://github.com/belomaxorka/360Health\n");
}

bool report_export(const SystemInfo *system, const Thermals *thermals, const DiskInfo *disk, char *message,
	size_t message_bytes)
{
	const time_t now = time(NULL);
	const struct tm *local = localtime(&now);
	char name[64] = "360Health-report.txt";
	char stamp[32] = "unknown";
	// A clock before 2020 was never set: a dated name would mislead.
	if (local && local->tm_year >= 120) {
		strftime(name, sizeof name, "360Health-%Y%m%d-%H%M%S.txt", local);
		strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", local);
	}
	FILE *file = fopen(name, "w");
	if (!file) {
		snprintf(message, message_bytes, "Could not save %s: %s", name, strerror(errno));
		HLOG_E("report: %s", message);
		return false;
	}
	report_write(file, stamp, system, thermals, disk);
	const bool ok = !ferror(file);
	if (fclose(file) != 0 || !ok) {
		snprintf(message, message_bytes, "Could not write %s: %s", name, strerror(errno));
		HLOG_E("report: %s", message);
		return false;
	}
	snprintf(message, message_bytes, "Saved %s", name);
	HLOG_I("report: saved %s", name);
	return true;
}
