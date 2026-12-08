// 360Health probe — log-only research executable.
// Writes game:\probe.log (next to the .xex) and mirrors everything to xbWatson.
#include <xtl.h>
#include "probe.h"
#include "log.h"

#define PROBE_VERSION "0.1.0"

void __cdecl main()
{
    if (!LogOpen("game:\\probe.log"))
        OutputDebugStringA("360Health probe: cannot create game:\\probe.log, logging to debug output only\r\n");

    Log("360Health probe " PROBE_VERSION " (built " __DATE__ " " __TIME__ ")");
    Log("Every line is flushed immediately: if the console hangs, the last line shows where.");

    ProbeSystem();
    ProbeSmc();
    ProbeDevices();
    ProbeDisk();

    LogSection("Done");
    LogClose();
    // Returning from main() goes back to the dashboard.
}
