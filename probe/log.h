// log.h — writes to game:\probe.log and to the debug output (xbWatson).
#pragma once
#include <xtl.h>

bool LogOpen(const char* path);
void LogClose();
void Log(const char* fmt, ...);
void LogSection(const char* title);
void LogHex(const void* data, unsigned len);
