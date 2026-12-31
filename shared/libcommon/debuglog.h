/*
 * debuglog.h -- debug log API
 *
 * Part of libcommon (shared/libcommon). Select a log file by name
 * (or full path) with selectLog(), then append messages to it with
 * dlog_write() (printf-style). Every call opens the file in append
 * mode, writes, and closes it again, so nothing is lost if the game
 * is switched away from or crashes before an explicit flush.
 *
 *     selectLog("wump.log");
 *     dlog_write("player entered room %d", room);
 */
#ifndef LIBCOMMON_DEBUGLOG_H
#define LIBCOMMON_DEBUGLOG_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Selects the log file that subsequent dlog_* calls append to.
 * `path` may be a bare filename or a full path.
 * Returns 1 on success, 0 if path is NULL/empty or too long. */
int selectLog(const char *path, int create_if_missing);

/* Returns the path passed to the most recent successful
 * selectLog() call, or NULL if none has been selected. */
const char *dlog_current(void);

/* Appends a single formatted, newline-terminated line to the
 * selected log file (printf-style format string). No-op (returns 0)
 * if no log has been selected. Returns 1 on success. */
int dlog_write(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* Like dlog_write(), but only writes if `enabled` is 1. */
int dlog_write_chk(int enabled, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

/* va_list variant of dlog_write(), for wrapping from other varargs
 * functions. */
int dlog_vwrite(const char *fmt, va_list ap);

/* Truncates the selected log file to zero length. Returns 1 on
 * success, 0 on failure. */
int dlog_clear(void);

#ifdef __cplusplus
}
#endif

#endif /* LIBCOMMON_DEBUGLOG_H */
