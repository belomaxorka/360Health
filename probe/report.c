// The text report X writes beside the .xex, to read on a PC or attach to an issue.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "health.h"
#include "xsdk/log.h"

// The serial goes into reports people post, so only its last four characters do.
static void masked_serial(const char *serial, char *out, size_t out_bytes)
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
	if (system->hardware_known)
		fprintf(file, "Hardware flags:    0x%08X (%u CPU threads, PCI bridge rev 0x%02X)\n",
			(unsigned)system->hardware_flags, system->cpus, system->pci_bridge_revision);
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

static void write_disk(FILE *file, const DiskInfo *disk)
{
	fprintf(file, "[Hard drive]  %s\n", grade_name(disk->grade));
	if (!disk->identified) {
		fprintf(file, "%s\n\n", disk->error[0] ? disk->error : "No hard drive found.");
		return;
	}
	char serial[sizeof disk->serial];
	masked_serial(disk->serial, serial, sizeof serial);
	fprintf(file, "Model:             %s\n", disk->model);
	fprintf(file, "Serial:            %s (masked)\n", serial);
	fprintf(file, "Firmware:          %s\n", disk->firmware);
	fprintf(file, "Capacity:          %.1f GB (%llu sectors)\n", (double)disk->sectors * 512.0 / 1e9,
		(unsigned long long)disk->sectors);
	fprintf(file, "SMART:             %s, %s\n", disk->smart_supported ? "supported" : "not supported",
		disk->smart_enabled ? "enabled" : "disabled");
	fprintf(file, "Drive self-status: %s\n", smart_status_name(disk->smart_status));
	fprintf(file, "Health:            %s (%s)\n", grade_name(disk->grade), disk->grade_reason);
	if (disk->have_temperature_range)
		fprintf(file, "Temperature:       %u C (lifetime min %u, max %u)\n", disk->temperature,
			disk->temperature_min, disk->temperature_max);
	else if (disk->have_temperature)
		fprintf(file, "Temperature:       %u C\n", disk->temperature);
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
		xsdk_log_write("report: %s", message);
		return false;
	}
	const Grade overall = grade_worst(disk->grade, thermals_grade(thermals));
	fprintf(file, "360Health %s report\n", app_version);
	fprintf(file, "Saved:             %s (console time)\n", stamp);
	fprintf(file, "Overall:           %s\n\n", grade_name(overall));
	write_disk(file, disk);
	write_thermals(file, thermals);
	write_system(file, system);
	fprintf(file, "Grades: HDD by SMART thresholds and sector counters (as CrystalDiskInfo); temperatures by rules of\n"
		      "thumb, CPU/GPU/EDRAM caution from 80 C, bad from 90 C, board 60 C / 70 C.\n"
		      "https://github.com/belomaxorka/360Health\n");
	const bool ok = !ferror(file);
	if (fclose(file) != 0 || !ok) {
		snprintf(message, message_bytes, "Could not write %s: %s", name, strerror(errno));
		xsdk_log_write("report: %s", message);
		return false;
	}
	snprintf(message, message_bytes, "Saved %s", name);
	xsdk_log_write("report: saved %s", name);
	return true;
}
