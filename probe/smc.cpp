// smc.cpp — read-only SMC queries.
#include "probe.h"
#include "kernel.h"
#include "log.h"

// Only query commands. 0x8x/0x9x are writes (power, LEDs, fans, tray) and are never sent.
static const BYTE kReadCommands[] = { 0x01, 0x04, 0x07, 0x0A, 0x0F, 0x12, 0x16, 0x17 };

static bool IsReadCommand(BYTE cmd)
{
    for (unsigned i = 0; i < sizeof(kReadCommands); i++)
        if (kReadCommands[i] == cmd) return true;
    return false;
}

bool SmcQuery(BYTE cmd, BYTE reply[16])
{
    if (!IsReadCommand(cmd)) {
        Log("  SMC 0x%02X refused: not a read command", cmd);
        return false;
    }
    BYTE req[16] = { 0 };
    req[0] = cmd;
    memset(reply, 0, 16);
    HalSendSMCMessage(req, reply);
    return true;
}

static float Temp(const BYTE* r, int idx)
{
    return (float)(r[2 * idx + 1] | (r[2 * idx + 2] << 8)) / 256.0f;
}

static const char* AvPackName(BYTE v)
{
    switch (v) {
    case 0x1F: return "HDMI";
    case 0x13: return "HDMI + audio";
    case 0x0F: return "Component";
    case 0x5B: return "VGA";
    case 0x43: return "Composite (TV)";
    case 0x4F: return "Composite (HD)";
    default:   return "unknown";
    }
}

void ProbeSmc()
{
    LogSection("SMC");
    BYTE r[16];

    for (unsigned i = 0; i < sizeof(kReadCommands); i++) {
        if (!SmcQuery(kReadCommands[i], r)) continue;
        Log("  cmd 0x%02X raw:", kReadCommands[i]);
        LogHex(r, 16);
    }

    if (SmcQuery(0x07, r))
        Log("  Temps: CPU %.1f C, GPU %.1f C, EDRAM %.1f C, Board %.1f C",
            Temp(r, 0), Temp(r, 1), Temp(r, 2), Temp(r, 3));
    if (SmcQuery(0x12, r))
        Log("  SMC version: %d.%d", r[2], r[3]);
    if (SmcQuery(0x01, r))
        Log("  Power-on reason: 0x%02X", r[1]);
    if (SmcQuery(0x0A, r)) {
        static const char* names[] = { "open", "unknown", "closed", "opening", "closing" };
        Log("  Tray: %s", names[(r[1] & 0x0F) % 5]);
    }
    if (SmcQuery(0x0F, r))
        Log("  AV pack: 0x%02X (%s)", r[1], AvPackName(r[1]));
    if (SmcQuery(0x17, r))
        Log("  Orientation: %s", (r[1] & 1) ? "vertical" : "horizontal");
}
