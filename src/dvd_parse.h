// dvd_parse.h: the DVD drive code that needs no kernel: the read-only command list, and parsing what the drive
// returns. dvd.c does the I/O and calls these; tests/ builds this file on a PC.
#ifndef HEALTH_DVD_PARSE_H
#define HEALTH_DVD_PARSE_H

#include <stdbool.h>
#include <stdint.h>

#include "health.h"

enum {
	// ATA IDENTIFY PACKET DEVICE: 512 bytes in the IDENTIFY layout (ACS-3 7.13).
	ATA_IDENTIFY_PACKET = 0xA1,
	DVD_DEVICE_TYPE_MMC = 0x05,
};

// The only command this program ever sends to the DVD drive: IDENTIFY PACKET DEVICE (A1h). Not the hard drive's
// list (ata_parse.c). Everything else is refused, PACKET (A0h) above all: it would carry any SCSI command.
bool dvd_allowed(uint8_t command);

// Model and firmware from IDENTIFY PACKET DEVICE (firmware words 23-26, model 27-46); never the serial (words 10-19).
// False unless word 0 says ATAPI (bits 15:14 = 10b) and the model is printable.
bool dvd_read_identify_packet(DvdInfo *dvd, const uint8_t *identify);

#endif
