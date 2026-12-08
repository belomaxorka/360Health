#include "scenes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ata_parse.h"
#include "dvd_parse.h"
#include "host.h"

const char *scene_name(Scene scene)
{
	static const char *const names[SCENES] = { "console-a", "console-b", "stress", "no-drive" };
	return names[scene];
}

static void put_word(uint8_t *data, int index, uint16_t value)
{
	data[index * 2] = (uint8_t)value;
	data[index * 2 + 1] = (uint8_t)(value >> 8);
}

static void put_string(uint8_t *data, int first_word, int words, const char *text)
{
	const size_t length = strlen(text);
	for (int i = 0; i < words * 2; i++)
		data[(first_word + i / 2) * 2 + (i % 2 ? 0 : 1)] = (size_t)i < length ? (uint8_t)text[i] : ' ';
}

static void put_qword(uint8_t *data, uint64_t value)
{
	for (int b = 0; b < 8; b++)
		data[b] = (uint8_t)(value >> (8 * b));
}

// Thermals from one SMC reply as the log dumped it, then a minute of readings around it for the graphs.
static void thermals_from(Thermals *thermals, const uint8_t first[16], float wobble)
{
	memset(thermals, 0, sizeof *thermals);
	thermals_add(thermals, first);
	for (int i = 1; i < THERMAL_HISTORY + 5; i++) {
		uint8_t reply[16];
		memcpy(reply, first, 16);
		for (int s = 0; s < SENSORS; s++) {
			const int step = (int)(wobble * 256.0f) * ((i * (s + 1)) % 7 - 3) / 3;
			const int value = (reply[2 * s + 1] | reply[2 * s + 2] << 8) + step;
			reply[2 * s + 1] = (uint8_t)value;
			reply[2 * s + 2] = (uint8_t)(value >> 8);
		}
		thermals_add(thermals, reply);
	}
}

static void stress_disk(DiskInfo *disk)
{
	Dumps dumps;
	memset(&dumps, 0, sizeof dumps);
	put_string(dumps.identify, 27, 20, "WDC WD10SPZX-00Z10T0 EXTENDED MODEL NAME");
	put_string(dumps.identify, 10, 10, STRESS_SERIAL);
	put_string(dumps.identify, 23, 4, "ABCDEFGH");
	put_word(dumps.identify, 100, 0xFFFF);
	put_word(dumps.identify, 101, 0xFFFF);
	put_word(dumps.identify, 102, 0xFFFF);
	put_word(dumps.identify, 82, 1);
	put_word(dumps.identify, 85, 1);
	put_word(dumps.identify, 169, 1);
	put_word(dumps.identify, 217, 0x0001);
	put_word(dumps.identify, 106, 0x5000);
	put_word(dumps.identify, 117, 2048);
	dumps.status[0] = 0xF4; // threshold exceeded
	dumps.status[1] = 0x2C;
	dumps.have_smart = dumps.have_thresholds = true;

	// Thirty attributes: the widest raw values, a bad one, sector counters at caution, a packed temperature.
	static const uint8_t ids[SMART_MAX_ATTRIBUTES] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x07, 0x08, 0x09, 0x0A, 0x0B,
		0x0C, 0xB1, 0xB3, 0xB5, 0xB6, 0xB7, 0xBB, 0xBC, 0xBD, 0xBE, 0xC0, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xF1,
		0xFA, 0xFF };
	for (int i = 0; i < SMART_MAX_ATTRIBUTES; i++) {
		uint8_t *entry = dumps.smart_data + 2 + i * 12;
		entry[0] = ids[i];
		entry[3] = 253;
		entry[4] = 253;
		uint64_t raw = 0xFFFFFFFFFFFFull;
		if (ids[i] == 0xC2)
			raw = 0x005A001E0055ull; // 85 C, 30-90
		else if (ids[i] == 0xBE)
			raw = 99;
		else if (ids[i] == 0xB1)
			raw = 0;
		for (int b = 0; b < 6; b++)
			entry[5 + b] = (uint8_t)(raw >> (8 * b));
		uint8_t *threshold = dumps.smart_thresholds + 2 + i * 12;
		threshold[0] = ids[i];
		threshold[1] = ids[i] == 0x03 ? 254 : 10;
	}
	dumps.smart_data[2 + 11 * 12 + 3] = 5; // B1 at 5: below its threshold of 10

	dumps.log_directory[0] = 1;
	dumps.log_directory[8] = 8;
	dumps.devstat_bytes = 8 * 512;
	put_qword(dumps.devstat, 0x0001);
	const uint8_t listed[] = { 0x00, 0x01, 0x05, 0x07 };
	dumps.devstat[8] = sizeof listed;
	memcpy(dumps.devstat + 9, listed, sizeof listed);
	uint8_t *page1 = dumps.devstat + 512, *page5 = dumps.devstat + 5 * 512, *page7 = dumps.devstat + 7 * 512;
	put_qword(page1, 0x010001);
	put_qword(page1 + 16, 0xC0000000FFFFFFFFull);
	put_qword(page1 + 24, 0xC0000FFFFFFFFFFFull);
	put_qword(page1 + 40, 0xC0000FFFFFFFFFFFull);
	put_qword(page5, 0x050001);
	put_qword(page5 + 8, 0xC000000000000055ull);
	put_qword(page5 + 32, 0xC00000000000007Dull);
	put_qword(page5 + 40, 0xC0000000000000D8ull);
	put_qword(page7, 0x070001);
	put_qword(page7 + 8, 0xC0000000000000FFull);
	fixture_disk(&dumps, disk);
}

// A drive as its IDENTIFY PACKET DEVICE answer would name it: an ATAPI CD/DVD device, model and firmware.
static void scene_dvd(DvdInfo *dvd, const char *model, const char *firmware)
{
	static uint8_t identify[512];
	memset(identify, 0, sizeof identify);
	put_word(identify, 0, 0x8580); // ATAPI, CD/DVD (05h), removable
	put_string(identify, 27, 20, model);
	put_string(identify, 23, 4, firmware);
	put_string(identify, 10, 10, "DVDSERIAL00000000000");
	memset(dvd, 0, sizeof *dvd);
	dvd->identified = dvd_read_identify_packet(dvd, identify);
	dvd->path = "handle";
}

void scene_build(Scene scene, SystemInfo *system, Thermals *thermals, DiskInfo *disk)
{
	memset(system, 0, sizeof *system);
	Dumps dumps;
	switch (scene) {
	case SCENE_A: {
		// logs/360Health-rgh-debug-2.log
		*system = (SystemInfo){ .kernel_known = true, .kernel_major = 2, .kernel_build = 17559, .hardware_known = true,
			.hardware_flags = 0x50000227, .cpus = 6, .pci_bridge_revision = 0x90, .smc_known = true, .smc_major = 2,
			.smc_minor = 5, .power_on_reason = 0x55, .tray = 2, .av_pack = 0x1F, .vertical = true };
		static const uint8_t reply[16] = { 0x07, 0x42, 0x44, 0x83, 0x40, 0xBF, 0x3D, 0x33, 0x2F, 0x29 };
		thermals_from(thermals, reply, 0.5f);
		fixture_load("hdd-st500lm012", &dumps);
		fixture_disk(&dumps, disk);
		// The drive's own IDENTIFY PACKET block (logs/360Health-rgh-dvd-9.log).
		static uint8_t identify[512];
		if (hex_load(FIXTURES_DIR "/dvd-dg16d5s/identify_packet.hex", identify, sizeof identify) != 512)
			abort();
		system->dvd.identified = dvd_read_identify_packet(&system->dvd, identify);
		system->dvd.path = "handle";
		// The flash and DashLaunch as console A gave them (logs/360Health-rgh-flash-1.log): an RGH3 image, known by
		// its CB_B.
		system->flash = (FlashInfo){ .read = true, .cb_build = 10918, .cb_flags = 0x0801, .cbb_build = 15432,
			.type = BOOT_RGH3 };
		system->dashlaunch = (DashLaunchInfo){ .loaded = true, .major = 3, .minor = 21, .target_kernel = 17559,
			.svn = 601 };
		break;
	}
	case SCENE_B: {
		// logs/360Health-devgl-debug-2.log
		*system = (SystemInfo){ .kernel_known = true, .kernel_major = 2, .kernel_build = 17559, .hardware_known = true,
			.hardware_flags = 0x00000223, .cpus = 6, .pci_bridge_revision = 0x02, .smc_known = true, .smc_major = 1,
			.smc_minor = 51, .power_on_reason = 0x11, .tray = 2, .av_pack = 0x03, .vertical = true };
		static const uint8_t reply[16] = { 0x07, 0x65, 0x44, 0x1B, 0x47, 0x8D, 0x43, 0xC9, 0x28, 0x41 };
		thermals_from(thermals, reply, 0.5f);
		fixture_load("ssd-870evo", &dumps);
		fixture_disk(&dumps, disk);
		break;
	}
	case SCENE_STRESS: {
		*system = (SystemInfo){ .kernel_known = true, .kernel_major = 65535, .kernel_minor = 65535,
			.kernel_build = 65535, .kernel_qfe = 65535, .hardware_known = true, .hardware_flags = 0xFFFFFFFF,
			.cpus = 255, .pci_bridge_revision = 0xFF, .smc_known = true, .smc_major = 255, .smc_minor = 255,
			.power_on_reason = 0xFF, .tray = 4, .av_pack = 0x4F, .vertical = false };
		uint8_t reply[16];
		smc_reply(reply, 125.0f, 89.9f, 100.0f, 70.0f);
		thermals_from(thermals, reply, 20.0f);
		stress_disk(disk);
		// A drive the app doesn't know, every field at its longest.
		scene_dvd(&system->dvd, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "WWWWWWWW");
		system->dvd.path = "object";
		snprintf(system->dvd.error, sizeof system->dvd.error, "%s",
			"IDENTIFY PACKET [handle]: not ATAPI data (ATA status 51); the object way answered");
		system->flash = (FlashInfo){ .read = true, .cb_build = 65535, .cb_flags = 0xFFFF, .cbb_build = 65535,
			.type = BOOT_GLITCH2M };
		snprintf(system->flash.error, sizeof system->flash.error, "%s",
			"no CB_B at 0x3FFFFF0 (magic FFFF); flash read at 0x3FFFFF0 failed: 0xC0000185, 0 bytes");
		system->dashlaunch = (DashLaunchInfo){ .loaded = true, .major = 65535, .minor = 65535, .target_kernel = 65535,
			.svn = 65535 };
		break;
	}
	default:
		memset(thermals, 0, sizeof *thermals);
		memset(disk, 0, sizeof *disk);
		system->tray = 1;
		snprintf(disk->error, sizeof disk->error,
			"No hard drive found (open: 0xC0000034); the object way failed too, 0xC0000034, after 2 tries");
		disk_grade(disk);
		snprintf(system->dvd.error, sizeof system->dvd.error, "The DVD drive did not answer in 12 s");
		snprintf(system->flash.error, sizeof system->flash.error, "could not open the flash: 0xC0000034");
		break;
	}
}
