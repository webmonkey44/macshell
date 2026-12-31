/*
 * machinedb.c -- Macintosh model identification, looked up on demand.
 *
 * The table lives in macmodels.json BESIDE THE APPLICATION, not
 * compiled in. Roughly 6 KB of model data would be 6 KB permanently
 * resident for something consulted once, by `fastfetch`, if ever. So
 * the file is opened when a lookup is needed, scanned a line at a
 * time, and closed -- nothing is cached and nothing is held.
 *
 * That is also why the JSON is written one object per line: it can be
 * scanned with fgets and a couple of string searches instead of a
 * parser holding a tree in memory. A real JSON parser here would cost
 * more RAM than the data it was reading.
 *
 * Adding a machine needs no rebuild -- edit the file.
 */

#include "machinedb.h"
#include "shellfs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define DB_NAME "macmodels.json"

/* Extracts "key":<number> or "key":"text" from one line. Returns 1 if
 * found. Deliberately not a JSON parser: the file's shape is fixed and
 * known, and a parser would defeat the point of not holding it. */
static int field_num(const char *line, const char *key, long *out) {
    char pat[32];
    const char *p;
    sprintf(pat, "\"%s\":", key);
    p = strstr(line, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ') p++;
    if (*p != '-' && (*p < '0' || *p > '9')) return 0;
    *out = atol(p);
    return 1;
}

static int field_str(const char *line, const char *key, char *out, int cap) {
    char pat[32];
    const char *p;
    int n = 0;
    sprintf(pat, "\"%s\":", key);
    p = strstr(line, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ') p++;
    if (*p != '"') return 0;
    p++;
    while (*p && *p != '"' && n < cap - 1) out[n++] = *p++;
    out[n] = '\0';
    return n > 0;
}

/* Opens the database next to the application. Returns NULL when it is
 * absent, which is not an error: callers fall back to what Gestalt
 * alone can tell them. */
static FILE *db_open(void) {
    return shfs_fopen(DB_NAME, "r");
}

int machinedb_available(void) {
    FILE *fp = db_open();
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

int machinedb_cpu(long cpuId, char *out, int cap) {
    FILE *fp = db_open();
    char line[256];
    int inCpu = 0, found = 0;

    if (!fp) return 0;
    while (!found && fgets(line, sizeof(line), fp)) {
        long id;
        if (strstr(line, "\"cpu\":")     && strstr(line, "[")) { inCpu = 1; continue; }
        if (strstr(line, "\"machine\":") && strstr(line, "[")) { inCpu = 0; continue; }
        if (!inCpu) continue;
        if (!field_num(line, "id", &id) || id != cpuId) continue;
        found = field_str(line, "name", out, cap);
    }
    fclose(fp);
    return found;
}

int machinedb_model(long machineId, MacModel *m) {
    FILE *fp = db_open();
    char line[256];
    int inMachine = 0, found = 0;

    if (!fp) return 0;
    memset(m, 0, sizeof(*m));
    while (!found && fgets(line, sizeof(line), fp)) {
        long id, v;
        if (strstr(line, "\"machine\":") && strstr(line, "[")) { inMachine = 1; continue; }
        if (!inMachine) continue;
        if (!field_num(line, "id", &id) || id != machineId) continue;
        field_str(line, "name", m->name, sizeof(m->name));
        field_str(line, "cpu",  m->cpu,  sizeof(m->cpu));
        field_str(line, "rom",  m->rom,  sizeof(m->rom));
        if (field_num(line, "mhz",  &v)) m->mhz  = (int)v;
        if (field_num(line, "year", &v)) m->year = (int)v;
        found = m->name[0] ? 1 : 0;
    }
    fclose(fp);
    return found;
}
