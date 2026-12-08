// Parses what the DVD drive returns; no kernel calls (dvd_parse.h). The I/O is dvd.c's.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ata_parse.h"
#include "dvd_parse.h"
#include "health.h"

bool dvd_allowed(uint8_t command)
{
	return command == ATA_IDENTIFY_PACKET;
}

bool dvd_read_identify_packet(DvdInfo *dvd, const uint8_t *identify)
{
	const uint16_t general = ata_word(identify, 0);
	if ((general >> 14) != 0x2)
		return false;
	char model[41], firmware[9];
	ata_string(identify, 27, 20, model);
	ata_string(identify, 23, 4, firmware);
	if (!model[0] || strchr(model, '?'))
		return false;
	dvd->device_type = (general >> 8) & 0x1F;
	snprintf(dvd->model, sizeof dvd->model, "%s", model);
	snprintf(dvd->firmware, sizeof dvd->firmware, "%s", firmware);
	return true;
}

// The drives Xbox 360s shipped with, by what their model string holds. The model is the drive's 8-character vendor
// and 16-character product, as the kernel's own drive table and flashing-tool logs give them ("PLDS    DG-16D5S",
// console A, run 19); the revision is the firmware field. Phat: TS-H943, GDR3120L, VAD6038 (the first BenQs say
// only "SATA    DVD-ROM"), DG-16D2S. Slim (S and E): DG-16D4S, DG-16D5S, DL10N. Anything else shows as the drive
// names itself.
static const struct {
	const char *product, *name;
} KNOWN_DRIVES[] = {
	{ "GDR3120L", "Hitachi-LG GDR-3120L" },
	{ "DL10N", "Hitachi-LG DL10N" },
	{ "TS-H943", "Toshiba-Samsung TS-H943" },
	{ "VAD6038", "BenQ VAD6038" },
	{ "SATA    DVD-ROM", "BenQ VAD6038" },
	{ "DG-16D2S", "Lite-On DG-16D2S" },
	{ "DG-16D4S", "Lite-On DG-16D4S" },
	{ "DG-16D5S", "Lite-On DG-16D5S" },
};

void dvd_model_text(const DvdInfo *dvd, char *out, size_t out_bytes)
{
	if (!dvd->identified) {
		snprintf(out, out_bytes, "-");
		return;
	}
	for (size_t i = 0; i < sizeof KNOWN_DRIVES / sizeof *KNOWN_DRIVES; i++)
		if (strstr(dvd->model, KNOWN_DRIVES[i].product)) {
			snprintf(out, out_bytes, "%s", KNOWN_DRIVES[i].name);
			return;
		}
	snprintf(out, out_bytes, "%s", dvd->model);
}
