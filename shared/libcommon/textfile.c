/*
 * textfile.c -- generic text file read/write API (see textfile.h)
 */
#include "textfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXTFILE_PATH_MAX 512

static char s_path[TEXTFILE_PATH_MAX];
static int  s_selected = 0;

/* Local, dependency-free bounded copy so this file doesn't need to
 * pull in the project's mac_compat.h strlcpy shim. Always
 * NUL-terminates dst (given size > 0). */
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

int textfile_select(const char *path)
{
    if (!path || path[0] == '\0')
        return 0;
    if (strlen(path) >= TEXTFILE_PATH_MAX)
        return 0;

    safe_copy(s_path, path, sizeof(s_path));
    s_selected = 1;
    return 1;
}

const char *textfile_current(void)
{
    return s_selected ? s_path : NULL;
}

int textfile_exists(void)
{
    if (!s_selected)
        return 0;
    FILE *fp = fopen(s_path, "r");
    if (!fp)
        return 0;
    fclose(fp);
    return 1;
}

int textfile_write(const char *text)
{
    if (!s_selected || !text)
        return 0;
    FILE *fp = fopen(s_path, "w");
    if (!fp)
        return 0;
    size_t len = strlen(text);
    size_t written = len ? fwrite(text, 1, len, fp) : 0;
    fclose(fp);
    return written == len;
}

int textfile_append(const char *text)
{
    if (!s_selected || !text)
        return 0;
    FILE *fp = fopen(s_path, "a");
    if (!fp)
        return 0;
    size_t len = strlen(text);
    size_t written = len ? fwrite(text, 1, len, fp) : 0;
    fclose(fp);
    return written == len;
}

char *textfile_read_all(size_t *out_len)
{
    if (!s_selected)
        return NULL;

    FILE *fp = fopen(s_path, "r");
    if (!fp)
        return NULL;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long size = ftell(fp);
    if (size < 0) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }

    size_t read_bytes = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    buf[read_bytes] = '\0';

    if (out_len)
        *out_len = read_bytes;
    return buf;
}

char *textfile_read_line(int line_number, char *buf, size_t bufsize)
{
    if (!s_selected || !buf || bufsize == 0 || line_number < 0)
        return NULL;

    FILE *fp = fopen(s_path, "r");
    if (!fp)
        return NULL;

    int current = 0;
    char *result = NULL;
    while (fgets(buf, (int)bufsize, fp)) {
        if (current == line_number) {
            size_t n = strlen(buf);
            while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
                buf[--n] = '\0';
            result = buf;
            break;
        }
        current++;
    }

    fclose(fp);
    return result;
}
