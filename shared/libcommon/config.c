/*
 * config.c -- simple "key=value" config file API (see config.h)
 */
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define CONFIG_PATH_MAX 512
#define CONFIG_LINE_MAX 256

static char s_path[CONFIG_PATH_MAX];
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

/* Trims trailing \r\n and leading/trailing whitespace in place. */
static char *trim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || isspace((unsigned char)s[n - 1])))
        s[--n] = '\0';
    while (*s && isspace((unsigned char)*s))
        s++;
    return s;
}

/* Splits a trimmed "key=value" line. Returns 1 on success and fills
 * key and val with pointers into `line` (both NUL-terminated in
 * place). Returns 0 for blank lines, comments, or malformed lines. */
static int split_line(char *line, char **key, char **val)
{
    char *t = trim(line);
    if (t[0] == '\0' || t[0] == '#')
        return 0;
    char *eq = strchr(t, '=');
    if (!eq)
        return 0;
    *eq = '\0';
    char *k = trim(t);
    char *v = trim(eq + 1);
    if (k[0] == '\0')
        return 0;
    *key = k;
    *val = v;
    return 1;
}

/* Creates a default config file with debug=1 */
static int config_create_default(const char *path)
{
    FILE *fp = fopen(path, "w");
    if (!fp)
        return 0;
    fprintf(fp, "debug=1\n");
    /* Add more defaults here in the future if needed, e.g.:
     * fprintf(fp, "log_level=info\n");
     * fprintf(fp, "port=8080\n");
     */
    fclose(fp);
    return 1;
}

int config_select(const char *path)
{
    if (!path || path[0] == '\0')
        return 0;
    if (strlen(path) >= CONFIG_PATH_MAX)
        return 0;

    safe_copy(s_path, path, sizeof(s_path));

    /* Check if file exists; if not, create default config */
    FILE *test = fopen(s_path, "r");
    if (!test) {
        if (!config_create_default(s_path)) {
            return 0;  /* Failed to create default */
        }
    } else {
        fclose(test);
    }

    s_selected = 1;
    return 1;
}

const char *config_current(void)
{
    return s_selected ? s_path : NULL;
}

char *config_get(const char *key, char *buf, size_t bufsize)
{
    if (!s_selected || !key || !buf || bufsize == 0)
        return NULL;

    FILE *fp = fopen(s_path, "r");
    if (!fp)
        return NULL;

    char line[CONFIG_LINE_MAX];
    char *result = NULL;
    while (fgets(line, sizeof(line), fp)) {
        char *k, *v;
        if (!split_line(line, &k, &v))
            continue;
        if (strcmp(k, key) == 0) {
            safe_copy(buf, v, bufsize);
            result = buf;
            break;
        }
    }
    fclose(fp);
    return result;
}

int config_get_int(const char *key, int default_value)
{
    char buf[64];
    if (!config_get(key, buf, sizeof(buf)))
        return default_value;
    char *end;
    long val = strtol(buf, &end, 10);
    if (end == buf)
        return default_value;
    return (int)val;
}

int config_set(const char *key, const char *value)
{
    if (!s_selected || !key || !value)
        return 0;

    /* Read the existing file (if any) into memory... (unchanged) */
    FILE *in = fopen(s_path, "r");
    char **lines = NULL;
    size_t count = 0, cap = 0;
    int replaced = 0;

    if (in) {
        char line[CONFIG_LINE_MAX];
        while (fgets(line, sizeof(line), in)) {
            char probe[CONFIG_LINE_MAX];
            safe_copy(probe, line, sizeof(probe));
            char *k, *v;
            int is_kv = split_line(probe, &k, &v);
            char *out_line;

            if (is_kv && strcmp(k, key) == 0) {
                size_t need = strlen(key) + strlen(value) + 3;
                out_line = (char *)malloc(need);
                if (out_line)
                    snprintf(out_line, need, "%s=%s\n", key, value);
                replaced = 1;
            } else {
                size_t n = strlen(line);
                out_line = (char *)malloc(n + 2);
                if (out_line) {
                    memcpy(out_line, line, n);
                    if (n == 0 || line[n - 1] != '\n') {
                        out_line[n] = '\n';
                        out_line[n + 1] = '\0';
                    } else {
                        out_line[n] = '\0';
                    }
                }
            }

            if (!out_line) {
                for (size_t i = 0; i < count; i++)
                    free(lines[i]);
                free(lines);
                fclose(in);
                return 0;
            }

            if (count == cap) {
                size_t new_cap = cap ? cap * 2 : 16;
                char **grown = (char **)realloc(lines, new_cap * sizeof(char *));
                if (!grown) {
                    free(out_line);
                    for (size_t i = 0; i < count; i++)
                        free(lines[i]);
                    free(lines);
                    fclose(in);
                    return 0;
                }
                lines = grown;
                cap = new_cap;
            }
            lines[count++] = out_line;
        }
        fclose(in);
    }

    FILE *out = fopen(s_path, "w");
    if (!out) {
        for (size_t i = 0; i < count; i++)
            free(lines[i]);
        free(lines);
        return 0;
    }

    for (size_t i = 0; i < count; i++) {
        fputs(lines[i], out);
        free(lines[i]);
    }
    free(lines);

    if (!replaced)
        fprintf(out, "%s=%s\n", key, value);

    fclose(out);
    return 1;
}

int config_set_int(const char *key, int value)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", value);
    return config_set(key, buf);
}
