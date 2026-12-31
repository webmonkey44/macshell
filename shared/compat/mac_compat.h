/*
 * mac_compat.h -- Retro68 / Classic Mac OS compatibility shims
 *
 * CRITICAL include-order rules for this toolchain:
 *
 *  1. Do NOT include <signal.h>. Retro68's sys/signal.h expects pid_t
 *     already defined; it conflicts with Mac Toolbox headers.
 *
 *  2. Do NOT redefine uint8_t/uint16_t/uint32_t — Retro68's stdlib.h
 *     pulls in stdint.h which already defines them.
 *
 *  3. Do NOT redeclare arc4random() or arc4random_uniform() —
 *     Retro68's stdlib.h declares them.
 *
 *  4. Do NOT forward-declare TickCount() — OSUtils.h (via Quickdraw.h)
 *     declares it as UInt32(void). Use (unsigned int)TickCount() directly
 *     after Toolbox headers are included.
 *
 *  5. This header must NOT be included from sys/types.h or any other
 *     stub header, because Mac Toolbox headers include sys/types.h
 *     before our C standard headers are set up.
 */

#ifndef MAC_COMPAT_H
#define MAC_COMPAT_H

#ifdef MAC_PORT

/* Architecture string */
#if defined(TARGET_CPU_PPC)
#  define MAC_ARCH_STR "PowerPC"
#elif defined(TARGET_CPU_68K)
#  define MAC_ARCH_STR "68k"
#else
#  define MAC_ARCH_STR "Unknown"
#endif

/*
 * Standard headers — in this exact order.
 * <stdlib.h> pulls in stdint.h (uint32_t etc) and declares arc4random*.
 * Do NOT include <signal.h> or <time.h> will break when signal.h is
 * processed before clock_t is visible.
 */
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
/* <signal.h> intentionally omitted — incompatible with Mac Toolbox headers */
/* <time.h>   included by game .c files directly after Mac headers */

/* POSIX process types not provided by Mac SDK */
typedef int          pid_t;
typedef int          uid_t;
typedef unsigned int u_int;
typedef unsigned long u_long;

/* BSD err/warn family */
static void err(int eval, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vfprintf(stderr, fmt, ap); va_end(ap);
    fprintf(stderr, "\n"); exit(eval);
}
static void errx(int eval, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vfprintf(stderr, fmt, ap); va_end(ap);
    fprintf(stderr, "\n"); exit(eval);
}
static void warn(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vfprintf(stderr, fmt, ap); va_end(ap);
    fprintf(stderr, "\n");
}
static void warnx(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vfprintf(stderr, fmt, ap); va_end(ap);
    fprintf(stderr, "\n");
}

/* strlcpy / strlcat — not in classic Mac libc */
static size_t mac_strlcpy(char *dst, const char *src, size_t size) {
    size_t len = strlen(src);
    if (size > 0) {
        size_t n = (len < size-1) ? len : size-1;
        memcpy(dst, src, n); dst[n] = '\0';
    }
    return len;
}
static size_t mac_strlcat(char *dst, const char *src, size_t size) {
    size_t dl = strlen(dst), sl = strlen(src);
    if (dl < size-1) {
        size_t n = (sl < size-1-dl) ? sl : size-1-dl;
        memcpy(dst+dl, src, n); dst[dl+n] = '\0';
    }
    return dl + sl;
}
#define strlcpy mac_strlcpy
#define strlcat mac_strlcat

static const char *getprogname(void) { return "bsdgame"; }

/* Signal number constants only — no function declarations */
#ifndef SIGINT
#  define SIGINT  2
#  define SIGQUIT 3
#  define SIGTERM 15
#endif

/* sleep stub */
static int mac_sleep(unsigned int s) { (void)s; return 0; }
#define sleep mac_sleep

#endif /* MAC_PORT */
#endif /* MAC_COMPAT_H */
