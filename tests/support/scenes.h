// scenes.h: whole console states for the layout and report tests: the two test consoles as their logs show them,
// and a stress case with everything at its longest and worst.
#ifndef TESTS_SCENES_H
#define TESTS_SCENES_H

#include "health.h"

typedef enum {
	SCENE_A, // console A: RGH, ST500LM012 HDD (fixture hdd-st500lm012)
	SCENE_B, // console B: DevGL, Samsung 870 EVO (fixture ssd-870evo)
	SCENE_STRESS, // a 40-character model, 30 attributes, bad and caution grades, hot sensors
	SCENE_NO_DRIVE, // IDENTIFY failed, the SMC gave nothing
	SCENES,
} Scene;

// The stress drive's serial: made up, and must never show unmasked in a report.
#define STRESS_SERIAL "TESTSERIAL0123456789"

const char *scene_name(Scene scene);
void scene_build(Scene scene, SystemInfo *system, Thermals *thermals, DiskInfo *disk);

#endif
