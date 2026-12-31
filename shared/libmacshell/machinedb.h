/*
 * machinedb.h -- Macintosh model identification from macmodels.json.
 *
 * The data sits in a file beside the application and is read ONLY when
 * a lookup is asked for, a line at a time, then closed. Nothing is
 * cached. About 6 KB of model tables would otherwise be resident for
 * the whole session to answer a question `fastfetch` asks once.
 *
 * Every function returns 0 when the file is missing or the id is
 * unknown; callers fall back to what Gestalt alone reports, so the
 * shell works with or without the file present.
 */
#pragma once

typedef struct {
    char name[48];
    char cpu[24];
    char rom[16];
    int  mhz;
    int  year;
} MacModel;

int machinedb_available(void);
int machinedb_cpu(long cpuId, char *out, int cap);
int machinedb_model(long machineId, MacModel *m);
