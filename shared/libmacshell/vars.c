/*
 * vars.c -- see vars.h.
 */

#include "vars.h"
#include <string.h>
#include <ctype.h>

typedef struct {
    char name[VAR_NAME_MAX + 1];
    char value[VAR_VAL_MAX + 1];
    int  used;
    int  exported;
} Var;

static Var gVars[VAR_MAX];

int var_name_valid(const char *name) {
    int i;
    if (!name || !name[0]) return 0;
    if (!isalpha((unsigned char)name[0]) && name[0] != '_') return 0;
    for (i = 1; name[i]; i++)
        if (!isalnum((unsigned char)name[i]) && name[i] != '_') return 0;
    return (int)strlen(name) <= VAR_NAME_MAX;
}

static Var *find(const char *name) {
    int i;
    for (i = 0; i < VAR_MAX; i++)
        if (gVars[i].used && strcmp(gVars[i].name, name) == 0) return &gVars[i];
    return NULL;
}

const char *var_get(const char *name) {
    Var *v = find(name);
    return v ? v->value : NULL;
}

/* Told about every change, so a frontend can make a setting REAL.
 *
 * $FONT and $FONTSIZE would otherwise be variables that merely record
 * an intention: setting one has to reach the window that draws the
 * text, and the shell core knows nothing about windows. One hook keeps
 * that knowledge where it belongs -- in the frontend -- while letting
 * the variable be the single place the setting lives. */
static void (*gWatcher)(const char *name, const char *value);

void var_watch(void (*fn)(const char *name, const char *value)) {
    gWatcher = fn;
}

int var_set(const char *name, const char *value) {
    Var *v;
    int i;
    if (!var_name_valid(name)) return -1;
    v = find(name);
    if (!v) {
        for (i = 0; i < VAR_MAX; i++)
            if (!gVars[i].used) { v = &gVars[i]; break; }
        if (!v) return -1;                 /* table full */
        v->used = 1;
        v->exported = 0;
        strncpy(v->name, name, VAR_NAME_MAX);
        v->name[VAR_NAME_MAX] = '\0';
    }
    strncpy(v->value, value ? value : "", VAR_VAL_MAX);
    v->value[VAR_VAL_MAX] = '\0';
    if (gWatcher) gWatcher(v->name, v->value);
    return 0;
}

int var_unset(const char *name) {
    Var *v = find(name);
    if (!v) return 0;                      /* unset of an unset var is fine */
    v->used = 0;
    v->exported = 0;
    v->name[0] = '\0';
    v->value[0] = '\0';
    return 0;
}

int var_export(const char *name) {
    Var *v = find(name);
    if (!v) {
        /* export of an unset name creates it empty but marked, which is
         * what POSIX requires */
        if (var_set(name, "") != 0) return -1;
        v = find(name);
        if (!v) return -1;
    }
    v->exported = 1;
    return 0;
}

int var_is_exported(const char *name) {
    Var *v = find(name);
    return v ? v->exported : 0;
}

int var_count(void) {
    int i, n = 0;
    for (i = 0; i < VAR_MAX; i++) if (gVars[i].used) n++;
    return n;
}

int var_at(int index, const char **name, const char **value, int *exported) {
    int i, n = 0;
    for (i = 0; i < VAR_MAX; i++) {
        if (!gVars[i].used) continue;
        if (n++ != index) continue;
        if (name)     *name = gVars[i].name;
        if (value)    *value = gVars[i].value;
        if (exported) *exported = gVars[i].exported;
        return 1;
    }
    return 0;
}

void var_sort(void) {
    /* Insertion sort over a 32-entry table: the simplest thing that
     * works, and the table is far too small for anything cleverer to
     * matter. */
    int i, j;
    for (i = 1; i < VAR_MAX; i++) {
        Var key;
        if (!gVars[i].used) continue;
        key = gVars[i];
        j = i - 1;
        while (j >= 0 && (!gVars[j].used || strcmp(gVars[j].name, key.name) > 0)) {
            gVars[j + 1] = gVars[j];
            j--;
        }
        gVars[j + 1] = key;
    }
}
