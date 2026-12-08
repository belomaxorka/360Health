// Host stand-in for xsdk's log.h: probe/hlog.h needs only xsdk_log_write. tests/support/host.c records each line.
#ifndef XSDK_LOG_H
#define XSDK_LOG_H

void xsdk_log_write(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
