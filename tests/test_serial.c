// No fixture may hold a drive's serial: every IDENTIFY (and a DVD drive's IDENTIFY PACKET) under tests/fixtures has
// words 10-19 (serial) and 108-111 (World Wide Name) zeroed, no '*' blanking left from a log, and a checksum that
// matches the zeroed block, so it says nothing about the serial. tools/extract_fixtures.py --check searches for the
// real serials where logs/ exists.
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "ata_parse.h"
#include "check.h"
#include "host.h"

static void check_identify(const char *name, const char *file)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s/%s", FIXTURES_DIR, name, file);
	uint8_t identify[512];
	CHECK_CONTEXT("%s", path);
	CHECK_INT(hex_load(path, identify, sizeof identify), 512);
	for (int w = 10; w <= 19; w++)
		CHECK_REPORT(ata_word(identify, w) == 0, "serial word %d is %04X, not zero", w, ata_word(identify, w));
	for (int w = 108; w <= 111; w++)
		CHECK_REPORT(ata_word(identify, w) == 0, "WWN word %d is %04X, not zero", w, ata_word(identify, w));
	int run = 0, longest = 0;
	for (int i = 0; i < 512; i++) {
		run = identify[i] == '*' ? run + 1 : 0;
		longest = run > longest ? run : longest;
	}
	CHECK_REPORT(longest < 8, "%d '*' bytes in a row: a log's blanked serial, not zeroed", longest);
	if (identify[510] == 0xA5) {
		unsigned sum = 0;
		for (int i = 0; i < 512; i++)
			sum += identify[i];
		CHECK_REPORT((sum & 0xFF) == 0, "checksum (word 255) not recomputed after zeroing: sum %02X", sum & 0xFF);
	}
	char serial[21];
	ata_string(identify, 10, 10, serial);
	CHECK_STR(serial, "");
}

int main(void)
{
	DIR *dir = opendir(FIXTURES_DIR);
	CHECK(dir != NULL);
	int fixtures = 0;
	for (struct dirent *entry; dir && (entry = readdir(dir)) != NULL;) {
		if (entry->d_name[0] == '.')
			continue;
		// A hard drive's folder holds identify.hex, a DVD drive's identify_packet.hex; each holds one.
		char path[512];
		snprintf(path, sizeof path, "%s/%s/identify_packet.hex", FIXTURES_DIR, entry->d_name);
		FILE *packet = fopen(path, "r");
		if (packet)
			fclose(packet);
		check_identify(entry->d_name, packet ? "identify_packet.hex" : "identify.hex");
		fixtures++;
	}
	if (dir)
		closedir(dir);
	CHECK_CONTEXT("%s", FIXTURES_DIR);
	CHECK(fixtures >= 3);
	return check_done("serial");
}
