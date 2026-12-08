// The X report: written for every scene with a fixed clock and compared with tests/golden/<scene>.txt. A changed
// report fails until the golden file is regenerated on purpose (UPDATE_GOLDEN=1) and the diff reviewed.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "health.h"
#include "hlog.h"
#include "host.h"
#include "scenes.h"

static const char STAMP[] = "2026-12-09 12:00:00";

static char *read_file(const char *path, size_t *bytes)
{
	FILE *file = fopen(path, "rb");
	if (!file)
		return NULL;
	fseek(file, 0, SEEK_END);
	const long length = ftell(file);
	fseek(file, 0, SEEK_SET);
	char *data = malloc((size_t)length + 1);
	*bytes = fread(data, 1, (size_t)length, file);
	data[*bytes] = 0;
	fclose(file);
	return data;
}

// The first line where a and b differ, for the failure message.
static int first_difference(const char *a, const char *b)
{
	int line = 1;
	for (; *a && *a == *b; a++, b++)
		line += *a == '\n';
	return line;
}

static void test_scene(Scene scene)
{
	static SystemInfo system;
	static Thermals thermals;
	static DiskInfo disk;
	scene_build(scene, &system, &thermals, &disk);
	// The stress scene also takes the report's other diagnostics branch: a hang trail and a log.
	snprintf(host_last_run_step, sizeof host_last_run_step, "%s",
		scene == SCENE_STRESS ? "disk: [handle] ATA B0/D5 log 04, 8 pages" : "");
	hlog_level = scene == SCENE_STRESS ? HLOG_INFO : HLOG_OFF;

	char *text = NULL;
	size_t length = 0;
	FILE *file = open_memstream(&text, &length);
	report_write(file, STAMP, &system, &thermals, &disk);
	fclose(file);
	hlog_level = HLOG_OFF;
	host_last_run_step[0] = 0;

	char path[512];
	snprintf(path, sizeof path, "%s/%s.txt", GOLDEN_DIR, scene_name(scene));
	CHECK_CONTEXT("%s", path);
	if (getenv("UPDATE_GOLDEN")) {
		FILE *out = fopen(path, "wb");
		CHECK(out != NULL);
		if (out) {
			fwrite(text, 1, length, out);
			fclose(out);
			printf("report: wrote %s\n", path);
		}
	}
	size_t golden_length = 0;
	char *golden = read_file(path, &golden_length);
	CHECK_REPORT(golden != NULL, "missing; run with UPDATE_GOLDEN=1 to write it, then review it");
	if (golden)
		CHECK_REPORT(golden_length == length && memcmp(golden, text, length) == 0,
			"differs from the report, first at line %d; rerun with UPDATE_GOLDEN=1 if the change is meant",
			first_difference(golden, text));

	// The serial shows only as its last four characters.
	CHECK(strstr(text, "Serial:") != NULL || !disk.identified);
	if (scene == SCENE_STRESS) {
		CHECK(strstr(text, STRESS_SERIAL) == NULL);
		CHECK(strstr(text, "TESTSERIAL") == NULL);
		CHECK(strstr(text, "Serial:            ****************6789 (masked)\n") != NULL);
		CHECK(strstr(text, "Last run:          did not exit normally; stopped at: disk: [handle] ATA B0/D5") != NULL);
	}
	free(golden);
	free(text);
	CHECK_CONTEXT("%s", "");
}

int main(void)
{
	for (Scene scene = 0; scene < SCENES; scene++)
		test_scene(scene);
	return check_done("report");
}
