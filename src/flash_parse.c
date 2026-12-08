// Parses the boot flash's plain headers and fences what may be read; no kernel calls (flash_parse.h). The I/O is
// flash.c's.
//
// Layout (xkelib kernel/keNand.h, big-endian): the header at 0 holds magic FF4Fh, the first CB's offset (+08h), the
// keyvault's size (+60h) and offset (+6Ch), the SMC image's size (+78h) and offset (+7Ch). Each bootloader starts with
// a 16-byte plain header: magic ("CB"), build, QFE, flags, entry, size.
#include <stdbool.h>
#include <stdint.h>

#include "flash_parse.h"
#include "health.h"

enum {
	// Every flash 360Health could meet is at most 64 MB of NAND, or the 48 MB raw image of a 4 GB Corona's eMMC.
	FLASH_MAX_OFFSET = 0x4000000,
	// Where the keyvault sits on every retail flash, fenced off whatever the header says.
	KEYVAULT_USUAL_OFFSET = 0x4000,
	KEYVAULT_USUAL_BYTES = 0x4000,
	BOOTLOADER_MAX_BYTES = 0x100000,
	HARDWARE_FLAG_EMMC = 0x00020000,
};

static uint16_t be16(const uint8_t *p)
{
	return (uint16_t)(p[0] << 8 | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static bool overlaps(uint32_t a, uint32_t a_bytes, uint32_t b, uint32_t b_bytes)
{
	if (!a_bytes || !b_bytes)
		return false;
	return (uint64_t)a < (uint64_t)b + b_bytes && (uint64_t)b < (uint64_t)a + a_bytes;
}

bool flash_read_allowed(const FlashLayout *layout, uint32_t offset, uint32_t bytes)
{
	if (offset == 0 && bytes == FLASH_HEADER_BYTES)
		return true;
	if (!layout || bytes != FLASH_BLDR_BYTES || offset < FLASH_HEADER_BYTES || offset >= FLASH_MAX_OFFSET)
		return false;
	if (offset != layout->cb_offset && (!layout->cbb_offset || offset != layout->cbb_offset))
		return false;
	if (overlaps(offset, bytes, KEYVAULT_USUAL_OFFSET, KEYVAULT_USUAL_BYTES))
		return false;
	if (overlaps(offset, bytes, layout->kv_offset, layout->kv_bytes ? layout->kv_bytes : KEYVAULT_USUAL_BYTES))
		return false;
	return !overlaps(offset, bytes, layout->smc_offset, layout->smc_bytes);
}

bool flash_parse_header(const uint8_t *header, FlashLayout *layout)
{
	*layout = (FlashLayout){ 0 };
	if (be16(header) != FLASH_MAGIC)
		return false;
	const uint32_t cb = be32(header + 0x08);
	if (cb < FLASH_HEADER_BYTES || cb >= FLASH_MAX_OFFSET)
		return false;
	layout->cb_offset = cb;
	layout->kv_bytes = be32(header + 0x60);
	layout->kv_offset = be32(header + 0x6C);
	layout->smc_bytes = be32(header + 0x78);
	layout->smc_offset = be32(header + 0x7C);
	return true;
}

bool flash_parse_bootloader(const uint8_t *header, FlashBootloader *bootloader)
{
	*bootloader = (FlashBootloader){
		.magic = be16(header),
		.build = be16(header + 2),
		.qfe = be16(header + 4),
		.flags = be16(header + 6),
		.entry = be32(header + 8),
		.size = be32(header + 12),
	};
	return (bootloader->magic & 0x43FF) == 0x4342 && bootloader->size >= FLASH_BLDR_BYTES &&
		bootloader->size <= BOOTLOADER_MAX_BYTES;
}

void flash_note_cb(FlashLayout *layout, const FlashBootloader *cb)
{
	layout->cbb_offset = 0;
	if (!(cb->flags & FLASH_CB_HAS_CBB))
		return;
	const uint64_t next = (uint64_t)layout->cb_offset + ((cb->size + 0xFu) & ~0xFu);
	if (next < FLASH_MAX_OFFSET)
		layout->cbb_offset = (uint32_t)next;
}

BootType flash_boot_type(uint16_t cb_build, uint16_t cb_flags, uint16_t cbb_build)
{
	if (cbb_build == FLASH_RGH3_CBB_BUILD)
		return BOOT_RGH3;
	switch (cb_build) {
	case 1921:
	case 4558:
	case 5770:
	case 6723:
		return BOOT_JTAG;
	case 4577:
	case 5772:
	case 6752:
	case 13121:
		return BOOT_GLITCH2;
	case 9188:
		// Bit 0 set: a devkit image's CB_A, the CB_B after it says Trinity or Corona.
		return (cb_flags & 1) ? BOOT_GLITCH2M : BOOT_GLITCH2;
	case 10375: // devkit Trinity
	case 14352: // devkit Corona
		return BOOT_GLITCH2M;
	default:
		break;
	}
	// DashLaunch takes any other CB for a fat glitch (RGH1) image. Only fat boards had RGH1: a slim build it doesn't
	// know stays unknown here.
	if (cb_build > 1000 && cb_build < 9000)
		return BOOT_GLITCH;
	return BOOT_UNKNOWN;
}

const char *flash_cb_board(uint16_t cb_build)
{
	if ((cb_build > 1000 && cb_build < 2000) || (cb_build > 7000 && cb_build < 8000))
		return "Xenon";
	if (cb_build > 4000 && cb_build < 5000)
		return "Zephyr";
	if (cb_build > 5000 && cb_build < 6000)
		return "Falcon";
	if (cb_build > 6000 && cb_build < 7000)
		return "Jasper";
	if (cb_build > 9000 && cb_build < 11000)
		return "Trinity";
	if (cb_build > 13000 && cb_build < 15000)
		return "Corona";
	if (cb_build > 16000 && cb_build < 17000)
		return "Winchester";
	return "unknown";
}

const char *boot_type_name(BootType type)
{
	switch (type) {
	case BOOT_JTAG: return "JTAG";
	case BOOT_GLITCH: return "Glitch (RGH1)";
	case BOOT_GLITCH2: return "Glitch2 (RGH1.2/2)";
	case BOOT_GLITCH2M: return "Glitch2m (devkit CB)";
	case BOOT_RGH3: return "RGH3";
	default: return "unknown";
	}
}

const char *flash_storage_name(uint32_t hardware_flags)
{
	return (hardware_flags & HARDWARE_FLAG_EMMC) ? "eMMC" : "NAND";
}
