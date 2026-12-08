# Logging: audit and proposed split

Status: **implemented** (option C with the recommendations: W + X1 + H, debug build as a second release asset);
tested on consoles A and B, docs/research.md run 9. X2, the upstream xsdk hook, is still to do.

Goal: release builds write nothing but the text report the user asks for with X. A diagnostic log exists in debug
builds or on request. The drive serial never appears unmasked in anything a user is told to share.

## 1. Audit

### 1.1 xsdk (pinned at `9e6de98`, the same commit as `XSDK_REF`)

- `xsdk_start` calls `xsdk_log_open()` before `main` with no condition (`src/start.c:79`). The file is
  `<xex stem>.log`, opened `FILE_OVERWRITE_IF` with 1 MB reserved, in the first of `game:\`,
  `\Device\Harddisk0\Partition1\`, `\Device\Mass0\`, `cache:\` that works (`src/log.c:36-41, 78-92, 155-171`).
  **Every launch creates or truncates `360Health.log` before our code runs**, and writes 2-3 `log:` lines into it.
- Writes are unbuffered: one synchronous `NtWriteFile` per line (`log.c:107-110, 190-205`). stdout and stderr also go
  to the log. Opt-ins beside the .xex: `dbgprint.txt` (DbgPrint, 3-7 ms a line) and `net_log.txt` (UDP).
- xsdk logs on its own: `log:` at open, `display:` at video init, `exit: status N` in `_exit` (`src/exit.c:48-52`),
  `exit: signal N` on abort, and failures from gpu, audio, net and file.
- **No off switch.** There is no weak hook, flag or CMake option. The only weak symbol in the SDK is
  `xsdk_network_limits` (`src/net.c:29`). Overriding `xsdk_log_open` with a strong symbol fails with duplicate
  symbols unless all six `xsdk_log_*` functions are replaced, which is too fragile.
- **Workaround without patching xsdk:**
  1. Call `xsdk_log_close()` first thing in `main`. It is safe: later writes return early, and the `_exit` close is
     harmless (`log.c:107, 221-231`).
  2. Then call `unlink(xsdk_log_path())`, which works once the file is closed (`src/path.c:322-348`). Xenia ignores
     the delete.
  3. The cost: one file is created and deleted per launch, and `exit: status` is lost. The file can't be kept from
     being created this way.
- **Smallest upstream change.** Add a weak `bool xsdk_log_enabled(void)` that returns true, modelled on
  `xsdk_network_limits`. `xsdk_log_open` would skip the file when it returns false, unless `log.txt` sits beside
  the .xex. The critical section must still be initialised, and writes stay no-ops. This is about 10 lines.
- **Cost of bumping `XSDK_REF`:** the toolchain cache key hashes only `xsdk/tools/toolchain/**` (`build.yml:41`).
  A bump that leaves the toolchain alone rebuilds only the SDK, about 1 minute. The ~25 minutes quoted in CLAUDE.md
  and `build.yml:11` apply only when the toolchain scripts change.

### 1.2 This repo: 67 log call sites

| Category | Where | Size per run |
|---|---|---|
| **Errors** | `kx:` export failures, `ui:`/GPU init, `smc:` failures (capped at 5), `disk:` refused commands and NTSTATUS, `devstat:` page errors, `report:` write errors | tens of bytes, only on failure |
| **Step trace** | `main:` section markers, `disk:` after each ATA ioctl (4-7 per access path), `input:` pad changes, `devices:` (only with `devices.txt`) | ~1 KB |
| **Info / summary** | version, kernel, SMC version, model and firmware, drive type, SMART table (up to 30 lines), devstat summaries, health line, resolution, temperature stats | ~2.5 KB |
| **Data dumps** (`kx_log_hex`) | IDENTIFY (twice if the fallback path runs), SMART data, thresholds, log directory, devstat pages 0-7, 8 SMC replies, hardware info, 6 export addresses | **64-85 % of the file**: 7.7 KB (HDD), 22 KB (SSD) |

Sample logs: HDD 210 lines / 11 KB, SSD 472 lines / 26 KB. `ui.c` does not log, and nothing logs per frame except
changes or failures.

**Identifiers in the log:**
- The IDENTIFY dump (`disk.c:676`) holds the **full serial** in words 10-19.
- The same dump holds the **WWN** in words 108-111. It is globally unique and non-zero on both test drives. The
  issue template warns about the serial only.
- Model and firmware are printed in clear, which is fine.
- Nothing reads the console serial, console ID, MAC or CPU key.
- `report.c` masks the serial to its last four characters and has no dumps.

**Gaps a bug report hits today:**
- Kernel, ATA and SMC calls are logged only *after* they return. A hang inside `ata_send`, an `NtCreateFile` or
  `HalSendSMCMessage` therefore leaves the *previous* step as the last line.
- ATA status and error registers are never logged.
- The xsdk commit is not logged.
- The report on X is saved from a running UI, so it can never record a hang.

### 1.3 Practice (official sources)

- **Compile-time ceiling plus run-time level.** ESP-IDF `CONFIG_LOG_MAXIMUM_LEVEL` drops anything above it from the
  image, and `esp_log_level_set` works only below that ceiling
  ([ESP-IDF log](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/log.html)).
  Zephyr has per-module compile-time levels and `LOG_HEXDUMP_*`
  ([Zephyr logging](https://docs.zephyrproject.org/latest/services/logging/index.html)). Linux `pr_debug` is
  compiled out unless `DEBUG` or `CONFIG_DYNAMIC_DEBUG` is set
  ([dynamic debug](https://docs.kernel.org/admin-guide/dynamic-debug-howto.html)).
- **Off by default, opt-in at run time.** Firefox logs nothing until `MOZ_LOG` is set
  ([Gecko logging](https://source.firefox.dev/docs/xpcom/logging.html)). Android uses `setprop log.tag.*` /
  `local.prop` ([Log](https://developer.android.com/reference/android/util/Log)). A marker file beside the .xex is
  the homebrew equivalent, the same pattern as xsdk's `dbgprint.txt`.
- **Hang and crash trail with the log off.** Linux keeps a persistent ring in pstore/ramoops, read after reboot,
  which is also suggested for hangs ([ramoops](https://docs.kernel.org/admin-guide/ramoops.html)). ESP-IDF saves a
  core dump on panic ([core dump](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/core_dump.html)).
  Sentry keeps breadcrumbs, a trail of the steps before an issue
  ([breadcrumbs](https://develop.sentry.dev/sdk/data-model/event-payloads/breadcrumbs/)).
- **Redaction by default.** `smartctl -q noserial` hides the serial and the ATA WWN, in debug output too
  ([smartctl(8)](https://raw.githubusercontent.com/smartmontools/smartmontools/master/smartmontools/smartctl.8.in)).
  Apple `OSLogPrivacy` offers `.private` and `mask: .hash`
  ([OSLogPrivacy](https://developer.apple.com/documentation/os/oslogprivacy)). Android says don't log sensitive
  data, and to mask it where it must appear
  ([log info disclosure](https://developer.android.com/privacy-and-security/risks/log-info-disclosure)). OWASP says
  to remove, mask or hash identifiers
  ([Logging Cheat Sheet](https://cheatsheetseries.owasp.org/cheatsheets/Logging_Cheat_Sheet.html)).

## 2. Building blocks

**W - one logging wrapper of our own** (`probe/hlog.h/.c`). It is needed by every option below.
- `HLOG_E/HLOG_T/HLOG_I/HLOG_D(module, fmt, ...)` writes the module prefix and has a compile-time ceiling
  `HLOG_MAX_LEVEL`. Calls above the ceiling compile to nothing.
- A run-time level, 0 for off.
- `hlog_hex()` blanks IDENTIFY words 10-19 (serial) and 108-111 (WWN) unless built with `HLOG_UNREDACTED`.
- `hlog_serial()` prints the masked serial, using the same code as `report.c`.
- Fixes the hang gap: a "before" trace line around each kernel, ATA and SMC call, ATA status and error registers,
  and the xsdk commit in the version line.
- Replaces the 67 direct `xsdk_log_write` calls.

**X - silencing xsdk's own file.**
- **X1:** `xsdk_log_close()` plus `unlink()` at the top of `main` when logging is off. No upstream change; a file is
  created and deleted on every launch.
- **X2:** upstream weak `xsdk_log_enabled()`. No file at all; needs an xsdk PR and an `XSDK_REF` bump (about 1 min of
  CI, see 1.1). X1 can ship now and be replaced by X2 later.

**H - hang trail when the log is off.**
- Before each risky step, write a step code (e.g. `disk.identify.handle`) to `360Health.step` beside the .xex,
  overwriting it in place. Delete the file on a clean exit.
- If the next launch finds the file, it shows "Last run stopped at: …" on screen and adds it to the report.
- The file holds step codes only, no identifiers.
- About 20 small writes per run. The trade-off: the release build briefly writes a file it then deletes.
- Variant **H0:** no trail. A user who hit a hang is asked to rerun with `debug.txt`.

## 3. Options

| | **A. Build option only** | **B. Run-time file only** | **C. Both (recommended)** |
|---|---|---|---|
| Release .xex | no log, ever (W ceiling = errors only, X1) | no log unless `debug.txt` beside the .xex | no log unless `debug.txt`; then errors, trace, info (no dumps) |
| Debug .xex | `-DHEALTH_DEBUG_LOG=ON`: everything incl. dumps | n/a (one binary, dumps included when `debug.txt` is present) | `HEALTH_DEBUG_LOG=ON`: everything incl. dumps, still redacted |
| CI publishes | release zip; debug .xex as a CI artifact or a second release asset | one .xex | release zip; `360Health-debug.xex` as a second asset |
| User reports a hang | needs a second binary from us | creates `debug.txt`, reruns | H trail on screen and in the report, or `debug.txt` for detail |
| Binary size | smallest release | all log strings shipped | dump code only in debug |
| Risk | two binaries to test | a user may forget `debug.txt` and leave logging on (harmless, redacted) | two builds to test, both small changes |

All three options share W, X1 now (X2 later), redaction in dumps, and the README and issue-template fix. The issue
template will say: attach the report, and attach `360Health.log` only if you made one with `debug.txt`. It also
warns about WWN.

**Recommendation: C + W + X1 + H.**
- The release build is silent by default and still carries a redacted log anyone can turn on without a second
  download.
- A hang leaves a breadcrumb that shows up in the next report.
- Developers get full dumps in a debug build.
- X2 goes upstream when convenient.

## 4. Questions for the owner

1. Option A, B or C?
2. Hang trail: H (step file, deleted on clean exit) or H0 (rerun with `debug.txt`)?
3. xsdk: X1 now and X2 upstream later, or wait for X2?
4. Debug build in CI: a second release asset, or a workflow artifact only?
