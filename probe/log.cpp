#include "log.h"
#include <stdio.h>
#include <stdarg.h>

static HANDLE g_file = INVALID_HANDLE_VALUE;

bool LogOpen(const char* path)
{
    g_file = CreateFile(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return g_file != INVALID_HANDLE_VALUE;
}

void LogClose()
{
    if (g_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_file);
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
}

static void Emit(const char* s)
{
    OutputDebugStringA(s);
    if (g_file != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteFile(g_file, s, (DWORD)strlen(s), &written, NULL);
        // Flush every line: if a test hangs or crashes the console,
        // everything up to that point is still on disk.
        FlushFileBuffers(g_file);
    }
}

void Log(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 3, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 3] = 0;
    strcat(buf, "\r\n");
    Emit(buf);
}

void LogSection(const char* title)
{
    Log("");
    Log("==== %s ====", title);
}

void LogHex(const void* data, unsigned len)
{
    const unsigned char* p = (const unsigned char*)data;
    for (unsigned off = 0; off < len; off += 16) {
        char line[128];
        int n = _snprintf(line, sizeof(line), "  %04X:", off);
        for (unsigned i = 0; i < 16; i++) {
            if (off + i < len) n += _snprintf(line + n, sizeof(line) - n, " %02X", p[off + i]);
            else               n += _snprintf(line + n, sizeof(line) - n, "   ");
        }
        n += _snprintf(line + n, sizeof(line) - n, "  ");
        for (unsigned i = 0; i < 16 && off + i < len; i++) {
            unsigned char c = p[off + i];
            line[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';
        }
        line[n] = 0;
        Log("%s", line);
    }
}
