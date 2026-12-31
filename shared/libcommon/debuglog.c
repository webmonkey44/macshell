/*
 * debuglog.c -- debug log API (see debuglog.h)
 *
 * Deliberately does not include <time.h> or any Mac Toolbox header:
 * shared/compat/mac_compat.h documents strict include-order
 * requirements around time.h/signal.h that only matter once Toolbox
 * headers are in play, and this module has no need for them. Callers
 * that want timestamped entries can format one themselves (e.g. with
 * TickCount() after Toolbox init) and pass it in the format string.
 */
#include "debuglog.h"
#include <stdio.h>
#include <string.h>

#define DLOG_PATH_MAX 512

static char s_path[DLOG_PATH_MAX];
static int s_selected = 0;

static void safe_copy(char *dst, const char *src, size_t size)
{
    if (size == 0)
        return;
    size_t n = strlen(src);
    if (n >= size)
        n = size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Creates an empty log file (or with a header comment if desired) */
static int dlog_create_default(const char *path)
{
    FILE *fp = fopen(path, "w");
    if (!fp)
        return 0;

    /* You can add a header here if you want */
    fprintf(fp, "# Debug log started\n");
    /* fprintf(fp, "# Created: ...\n"); */

    fclose(fp);
    return 1;
}

/*
 * selectLog - Select log file path.
 * If create_if_missing is 1 (default behavior), the file is created if it doesn't exist.
 * Pass 0 to disable automatic creation.
 */
int selectLog(const char *path, int create_if_missing) /*1 for create, 0 for not create*/
{
    if (!path || path[0] == '\0')
        return 0;
    if (strlen(path) >= DLOG_PATH_MAX)
        return 0;

    safe_copy(s_path, path, sizeof(s_path));

    if (create_if_missing) {
        FILE *test = fopen(s_path, "r");
        if (!test) {
            /* File doesn't exist → create it */
            if (!dlog_create_default(s_path)) {
                return 0;   /* Failed to create */
            }
        } else {
            fclose(test);
        }
    }

    s_selected = 1;
    return 1;
}


const char *dlog_current(void)
{
    return s_selected ? s_path : NULL;
}

int dlog_vwrite(const char *fmt, va_list ap)
{
    if (!s_selected || !fmt)
        return 0;
    FILE *fp = fopen(s_path, "a");
    if (!fp)
        return 0;
    vfprintf(fp, fmt, ap);
    fputc('\n', fp);
    fclose(fp);
    return 1;
}

int dlog_write(const char *fmt, ...)
{
    if (!s_selected || !fmt)
        return 0;
    va_list ap;
    va_start(ap, fmt);
    int ok = dlog_vwrite(fmt, ap);
    va_end(ap);
    return ok;
}

int dlog_write_chk(int enabled, const char *fmt, ...)
{
    if (enabled != 1)
        return 0;

    if (!s_selected || !fmt)
        return 0;

    va_list ap;
    va_start(ap, fmt);
    int ok = dlog_vwrite(fmt, ap);
    va_end(ap);

    return ok;
}

int dlog_clear(void)
{
    if (!s_selected)
        return 0;
    FILE *fp = fopen(s_path, "w");
    if (!fp)
        return 0;
    fclose(fp);
    return 1;
}
