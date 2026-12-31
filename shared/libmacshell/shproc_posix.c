/*
 * shproc_posix.c -- see shproc.h. The desktop half.
 *
 * The desktop builds exist to develop the shell, not to manage another
 * operating system's processes. Reading /proc or calling kill() here
 * would test nothing about the Process Manager path that matters, and
 * would look like success while doing so -- the kind of simulated pass
 * this project has been caught by before. So only this process is
 * reported, and quitting anything is declined.
 */

#include <string.h>

#include "shproc.h"

int shproc_next(ShProcIter *iter, ShProcInfo *out) {
    if (!iter || !out || iter->started) return 0;
    memset(out, 0, sizeof(*out));
    out->pid = 1;
    strcpy(out->name, "macshell");
    strcpy(out->creator, "MShl");
    out->isSelf = 1;
    iter->started = 1;
    return 1;
}

int shproc_quit(long pid, char *err, int errCap) {
    const char *why = "managing processes is only implemented on Classic Mac OS";
    int n = 0;
    (void)pid;
    if (!err || errCap <= 0) return 1;
    while (why[n] && n < errCap - 1) { err[n] = why[n]; n++; }
    err[n] = '\0';
    return 1;
}

int shproc_arch(long pid, char *out, int cap) {
    (void)pid;
    if (!out || cap < 6) return 1;
    /* The desktop builds are native code for the host, not Macintosh
     * code of either kind. Saying "host" is truer than "68k". */
    strncpy(out, "host", (size_t)cap - 1);
    out[cap - 1] = '\0';
    return 0;
}

/* Reading another process's memory on the host would need ptrace or
 * /proc/<pid>/mem and would prove nothing about the Macintosh path,
 * where the whole point is that there is one flat unprotected address
 * space. Declined. */
int shproc_read(long pid, unsigned long offset, void *buf, int len,
                char *err, int errCap) {
    const char *why = "reading process memory is only implemented on Classic Mac OS";
    int n = 0;
    (void)pid; (void)offset; (void)buf; (void)len;
    if (!err || errCap <= 0) return -1;
    while (why[n] && n < errCap - 1) { err[n] = why[n]; n++; }
    err[n] = '\0';
    return -1;
}

int shproc_activate(long pid, char *err, int errCap) {
    const char *why = "task switching is only implemented on Classic Mac OS";
    int n = 0;
    (void)pid;
    if (!err || errCap <= 0) return 1;
    while (why[n] && n < errCap - 1) { err[n] = why[n]; n++; }
    err[n] = '\0';
    return 1;
}
