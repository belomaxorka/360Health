// probe.h — the individual probe stages.
#pragma once
#include <xtl.h>

bool SmcQuery(BYTE cmd, BYTE reply[16]);

void ProbeSystem();     // kernel version, hardware info
void ProbeSmc();        // temperatures and other SMC queries
void ProbeDevices();    // enumerate \Device object directory
void ProbeDisk();       // ATA IDENTIFY / SMART through candidate IOCTLs
