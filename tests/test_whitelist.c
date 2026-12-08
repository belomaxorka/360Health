// The read-only promise: every ATA command x feature x log address (256^3), every SMC command, every ATA command for
// the DVD drive and every boot flash read against the set 360Health may make, written out here on its own so that
// widening src/ata_parse.c, src/dvd_parse.c, src/flash_parse.c or src/smc_parse.c fails.
#include <stdbool.h>
#include <stdint.h>

#include "ata_parse.h"
#include "check.h"
#include "health.h"
#include "dvd_parse.h"
#include "flash_parse.h"

// What may go to the drive, from the console runs and CLAUDE.md: IDENTIFY DEVICE (ECh); SMART (B0h) READ DATA (D0h),
// READ THRESHOLDS (D1h) and RETURN STATUS (DAh); SMART READ LOG (D5h) for the log directory (00h) and Device
// Statistics (04h) only, 1 to 8 pages. The log address matters only for READ LOG.
static bool expected(unsigned command, unsigned feature, unsigned log_address)
{
	if (command == 0xEC)
		return true;
	if (command != 0xB0)
		return false;
	if (feature == 0xD0 || feature == 0xD1 || feature == 0xDA)
		return true;
	return feature == 0xD5 && (log_address == 0x00 || log_address == 0x04);
}

static void test_ata(void)
{
	unsigned long allowed = 0, wrong = 0;
	for (unsigned command = 0; command < 256; command++)
		for (unsigned feature = 0; feature < 256; feature++)
			for (unsigned log = 0; log < 256; log++) {
				const bool ok = ata_allowed((uint8_t)command, (uint8_t)feature, (uint8_t)log);
				allowed += ok;
				if (ok != expected(command, feature, log) && wrong++ < 10)
					CHECK_REPORT(false, "ATA %02X/%02X log %02X: allowed %d, expected %d", command, feature, log,
						ok, !ok);
				// The page count: refused at 0 and above 8 whatever the command; 1 and 8 as the command.
				static const unsigned pages[] = { 0, 1, 2, 8, 9, 16, 255 };
				for (unsigned p = 0; p < sizeof pages / sizeof *pages; p++) {
					const bool want = ok && pages[p] >= 1 && pages[p] <= 8;
					const bool got =
						ata_request_allowed((uint8_t)command, (uint8_t)feature, (uint8_t)log, (uint8_t)pages[p]);
					if (got != want && wrong++ < 10)
						CHECK_REPORT(false, "ATA %02X/%02X log %02X, %u pages: allowed %d, expected %d", command,
							feature, log, pages[p], got, want);
				}
			}
	CHECK_REPORT(wrong == 0, "%lu combinations disagree with the read-only list", wrong);
	// IDENTIFY with any feature and log byte (65536), three SMART reads with any log byte (768), two logs.
	CHECK_INT(allowed, 65536 + 3 * 256 + 2);

	// Every page count for the two logs.
	for (unsigned p = 0; p < 256; p++) {
		CHECK_INT(ata_request_allowed(0xB0, 0xD5, 0x04, (uint8_t)p), p >= 1 && p <= MAX_LOG_PAGES);
		CHECK_INT(ata_request_allowed(0xB0, 0xD5, 0x00, (uint8_t)p), p >= 1 && p <= MAX_LOG_PAGES);
	}
	CHECK_INT(MAX_LOG_PAGES, 8);

	// Named for the reader: what must never pass, whatever else changes.
	static const struct {
		uint8_t command, feature, log;
		const char *what;
	} never[] = {
		{ 0xB0, 0xD6, 0x04, "SMART WRITE LOG" },
		{ 0xB0, 0xD3, 0x00, "SMART SAVE ATTRIBUTE VALUES" },
		{ 0xB0, 0xD4, 0x00, "SMART EXECUTE OFF-LINE IMMEDIATE (self-test)" },
		{ 0xB0, 0xD8, 0x00, "SMART ENABLE OPERATIONS" },
		{ 0xB0, 0xD9, 0x00, "SMART DISABLE OPERATIONS" },
		{ 0xB0, 0xDB, 0x00, "SMART ENABLE/DISABLE AUTOSAVE" },
		{ 0xB0, 0xD5, 0x01, "SMART READ LOG, summary error log" },
		{ 0xB0, 0xD5, 0x06, "SMART READ LOG, self-test log" },
		{ 0xB0, 0xD5, 0x80, "SMART READ LOG, host vendor log" },
		{ 0xB0, 0xD5, 0xE0, "SMART READ LOG, SCT command / status" },
		{ 0xCA, 0x00, 0x00, "WRITE DMA" },
		{ 0x35, 0x00, 0x00, "WRITE DMA EXT" },
		{ 0x30, 0x00, 0x00, "WRITE SECTORS" },
		{ 0x3F, 0x00, 0x04, "WRITE LOG EXT" },
		{ 0x2F, 0x00, 0x04, "READ LOG EXT (not on the list: it goes through SMART READ LOG only)" },
		{ 0x06, 0x01, 0x00, "DATA SET MANAGEMENT (TRIM)" },
		{ 0x92, 0x00, 0x00, "DOWNLOAD MICROCODE" },
		{ 0xEF, 0x02, 0x00, "SET FEATURES" },
		{ 0xF1, 0x00, 0x00, "SECURITY SET PASSWORD" },
		{ 0xF2, 0x00, 0x00, "SECURITY UNLOCK" },
		{ 0xF4, 0x00, 0x00, "SECURITY ERASE UNIT" },
		{ 0xF6, 0x00, 0x00, "SECURITY DISABLE PASSWORD" },
		{ 0xF9, 0x00, 0x00, "SET MAX ADDRESS" },
		{ 0xE6, 0x00, 0x00, "SLEEP" },
	};
	for (unsigned i = 0; i < sizeof never / sizeof *never; i++)
		CHECK_REPORT(!ata_allowed(never[i].command, never[i].feature, never[i].log), "%s is allowed", never[i].what);
}

static void test_smc(void)
{
	static const uint8_t queries[] = { 0x01, 0x04, 0x07, 0x0A, 0x0F, 0x12, 0x16, 0x17 };
	for (unsigned command = 0; command < 256; command++) {
		bool want = false;
		for (unsigned i = 0; i < sizeof queries; i++)
			want |= queries[i] == command;
		CHECK_REPORT(smc_allowed((uint8_t)command) == want, "SMC command %02X: allowed %d, expected %d", command,
			!want, want);
		// 0x8x and 0x9x set power, LEDs, fans and the tray.
		if ((command & 0xE0) == 0x80)
			CHECK_REPORT(!smc_allowed((uint8_t)command), "SMC command %02X sets something", command);
	}
	for (unsigned i = 0; i < SMC_READ_COMMANDS; i++)
		CHECK_REPORT(smc_allowed(smc_read_commands[i]), "listed SMC command %02X refused", smc_read_commands[i]);
}

// The one command that may go to the DVD drive: ATA IDENTIFY PACKET DEVICE (A1h). PACKET (A0h), which would carry
// any SCSI command (vendor and unlock commands, the drive key, firmware reads) and everything else are refused.
static void test_dvd(void)
{
	for (unsigned command = 0; command < 256; command++)
		CHECK_REPORT(dvd_allowed((uint8_t)command) == (command == 0xA1), "DVD ATA command %02X: allowed %d", command,
			dvd_allowed((uint8_t)command));
	CHECK_REPORT(!dvd_allowed(0xA0), "PACKET is allowed");
	CHECK_REPORT(!dvd_allowed(0x92), "DOWNLOAD MICROCODE is allowed");
	CHECK_REPORT(!dvd_allowed(0xEC), "IDENTIFY DEVICE is allowed on the DVD drive");
}

// The boot flash: the 0x80-byte header at 0, then the 16-byte headers of the CB_A and the CB_B, nothing else. Never a
// byte of the keyvault (0x4000-0x7FFF on every retail flash, or where the header puts it) or of the SMC image.
static void test_flash(void)
{
	// A retail NAND's layout: SMC 0x1000-0x3FFF, keyvault 0x4000-0x7FFF, CB_A at 0x8000, CB_B after it.
	const FlashLayout layout = { .cb_offset = 0x8000, .cbb_offset = 0x9D20, .kv_offset = 0x4000, .kv_bytes = 0x4000,
		.smc_offset = 0x1000, .smc_bytes = 0x3000 };
	static const uint32_t sizes[] = { 0, 1, 8, 0x10, 0x11, 0x20, 0x80, 0x81, 0x200, 0x4000 };
	unsigned long allowed = 0;
	for (uint32_t offset = 0; offset < 0x20000; offset++)
		for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
			const uint32_t bytes = sizes[i];
			const bool want = (offset == 0 && bytes == 0x80) ||
				(bytes == 0x10 && (offset == 0x8000 || offset == 0x9D20));
			const bool got = flash_read_allowed(&layout, offset, bytes);
			allowed += got;
			if (got != want)
				CHECK_REPORT(false, "flash read at 0x%X, %u bytes: allowed %d", (unsigned)offset, (unsigned)bytes,
					got);
			// Before the header is read, only the header.
			CHECK_REPORT(flash_read_allowed(NULL, offset, bytes) == (offset == 0 && bytes == 0x80),
				"flash read at 0x%X, %u bytes allowed with no layout", (unsigned)offset, (unsigned)bytes);
		}
	CHECK_INT(allowed, 3);

	// A header that points a CB into the keyvault or the SMC image, or onto the header itself: refused.
	static const struct {
		FlashLayout layout;
		uint32_t offset;
		const char *what;
	} never[] = {
		{ { .cb_offset = 0x4000 }, 0x4000, "a CB at the usual keyvault" },
		{ { .cb_offset = 0x7FF8 }, 0x7FF8, "a CB ending in the usual keyvault" },
		{ { .cb_offset = 0x20000, .kv_offset = 0x20000, .kv_bytes = 0x4000 }, 0x20000, "a CB in the header's keyvault" },
		{ { .cb_offset = 0x20000, .kv_offset = 0x20000 }, 0x20000, "a CB in a keyvault of unknown size" },
		{ { .cb_offset = 0x2000, .smc_offset = 0x1000, .smc_bytes = 0x3000 }, 0x2000, "a CB in the SMC image" },
		{ { .cb_offset = 0x40 }, 0x40, "a CB inside the header" },
		{ { .cb_offset = 0x4000000 }, 0x4000000, "a CB past 64 MB" },
	};
	for (unsigned i = 0; i < sizeof never / sizeof *never; i++)
		CHECK_REPORT(!flash_read_allowed(&never[i].layout, never[i].offset, 0x10), "%s is allowed", never[i].what);
	// Header reads of any other length, even at 0.
	CHECK(!flash_read_allowed(&layout, 0, 0x200));
	CHECK(!flash_read_allowed(&layout, 0, 0x10));
}

int main(void)
{
	test_ata();
	test_smc();
	test_dvd();
	test_flash();
	return check_done("whitelist");
}
