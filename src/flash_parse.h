// flash_parse.h: the boot flash code that needs no kernel: the read fence, parsing the two plain headers 360Health
// reads, and naming the boot image from the CB's build as DashLaunch does. flash.c does the I/O and calls these;
// tests/ builds this file on a PC.
#ifndef HEALTH_FLASH_PARSE_H
#define HEALTH_FLASH_PARSE_H

#include <stdbool.h>
#include <stdint.h>

#include "health.h"

enum {
	// The flash header at offset 0 (xkelib BLDR_FLASH): magic, the first CB's offset, the keyvault's and the SMC's.
	FLASH_HEADER_BYTES = 0x80,
	FLASH_MAGIC = 0xFF4F,
	// A bootloader's plain header (BLDR_HEADER): magic, build, QFE, flags, entry, size. The body after it is
	// encrypted and never read.
	FLASH_BLDR_BYTES = 0x10,
	// CB flags bit: a CB_B follows this CB_A (split bootloader).
	FLASH_CB_HAS_CBB = 0x0800,
};

// Where things are in the flash, from its header. cbb_offset is set once the CB_A header says a CB_B follows.
typedef struct {
	uint32_t cb_offset, cbb_offset;
	uint32_t kv_offset, kv_bytes;
	uint32_t smc_offset, smc_bytes;
} FlashLayout;

typedef struct {
	uint16_t magic, build, qfe, flags;
	uint32_t entry, size;
} FlashBootloader;

// The only reads 360Health makes from \Device\Flash: the 0x80-byte header at offset 0, then the 16-byte header of the
// CB_A and of the CB_B the header and the CB_A point to. Never a byte of the keyvault or the SMC image, whatever the
// header says. layout is NULL before the header is read.
bool flash_read_allowed(const FlashLayout *layout, uint32_t offset, uint32_t bytes);

// The flash header; false unless the magic is FF4Fh and the CB offset is past the header.
bool flash_parse_header(const uint8_t *header, FlashLayout *layout);
// A bootloader header; false unless its magic is a CB's ("CB", or "SB" on old images: magic & 43FFh = 4342h).
bool flash_parse_bootloader(const uint8_t *header, FlashBootloader *bootloader);
// Notes the CB_A in the layout: where its CB_B starts, if it has one (cb_offset + size rounded up to 16).
void flash_note_cb(FlashLayout *layout, const FlashBootloader *cb);

// RGH3's CB_B: its own 0x400-byte loader, whose build field holds 15432, its author's handle (console A, run 20).
enum { FLASH_RGH3_CBB_BUILD = 15432 };

// The boot image's type from the CB_A's build and flags, DashLaunch's table (installer/usvr nand.cpp), and from the
// CB_B's build (0 if none) for RGH3, which that table doesn't know.
BootType flash_boot_type(uint16_t cb_build, uint16_t cb_flags, uint16_t cbb_build);
// The board a CB build is for, from its range: "Xenon" to "Winchester", or "unknown".
const char *flash_cb_board(uint16_t cb_build);

#endif
