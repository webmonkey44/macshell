/*
 * shalias.c -- see shalias.h.
 *
 * A fixed table, no allocation, matching the rest of this library. On a
 * machine with a few hundred K the twenty-four slots below cost about
 * 4K and cannot fragment the heap; a growable list would cost more in
 * code than it saves in memory.
 */

#include <string.h>

#include "shalias.h"
#include "shell.h"     /* SH_MAX_LINE */

typedef struct {
    int  used;
    char name[ALIAS_NAME_MAX + 1];
    char value[ALIAS_VAL_MAX + 1];
} Alias;

static Alias gTable[ALIAS_MAX];

static void copy_into(char *dst, int cap, const char *src) {
    int n = 0;
    while (src[n] && n < cap) { dst[n] = src[n]; n++; }
    dst[n] = '\0';
}

static Alias *find(const char *name) {
    int i;
    if (!name || !*name) return 0;
    for (i = 0; i < ALIAS_MAX; i++)
        if (gTable[i].used && strcmp(gTable[i].name, name) == 0)
            return &gTable[i];
    return 0;
}

/* A name that could not be typed as a command is not worth storing:
 * spaces and the shell's own metacharacters would make it unreachable,
 * so refusing beats accepting something that can never be used. */
static int name_ok(const char *name) {
    const char *p;
    if (!name || !*name) return 0;
    for (p = name; *p; p++) {
        if (*p == ' '  || *p == '\t' || *p == '=' || *p == '/' ||
            *p == '\'' || *p == '"'  || *p == ';' || *p == '&' ||
            *p == '|'  || *p == '<'  || *p == '>' || *p == '#')
            return 0;
    }
    return (int)strlen(name) <= ALIAS_NAME_MAX;
}

int alias_set(const char *name, const char *value) {
    Alias *a;
    int i;

    if (!name_ok(name) || !value) return -1;

    a = find(name);
    if (!a) {
        for (i = 0; i < ALIAS_MAX; i++)
            if (!gTable[i].used) { a = &gTable[i]; break; }
        if (!a) return -1;                  /* table full */
        a->used = 1;
        copy_into(a->name, ALIAS_NAME_MAX, name);
    }
    copy_into(a->value, ALIAS_VAL_MAX, value);
    return 0;
}

const char *alias_get(const char *name) {
    Alias *a = find(name);
    return a ? a->value : 0;
}

int alias_unset(const char *name) {
    Alias *a = find(name);
    if (!a) return -1;
    a->used = 0;
    return 0;
}

int alias_count(void) {
    int i, n = 0;
    for (i = 0; i < ALIAS_MAX; i++) if (gTable[i].used) n++;
    return n;
}

int alias_at(int index, const char **name, const char **value) {
    int i, n = 0;
    for (i = 0; i < ALIAS_MAX; i++) {
        if (!gTable[i].used) continue;
        if (n++ != index) continue;
        if (name)  *name  = gTable[i].name;
        if (value) *value = gTable[i].value;
        return 0;
    }
    return -1;
}

/* ---- expansion ------------------------------------------------------ */

/* The first word, and where the rest of the line begins. */
static int first_word(const char *line, char *out, int cap, const char **rest) {
    int n = 0;
    while (*line == ' ' || *line == '\t') line++;
    while (*line && *line != ' ' && *line != '\t' && n < cap - 1)
        out[n++] = *line++;
    out[n] = '\0';
    *rest = line;
    return n;
}

void alias_expand(char *line, int cap) {
    char word[ALIAS_NAME_MAX + 2];
    static char build[ALIAS_VAL_MAX + SH_MAX_LINE + 2];   /* done before the command runs */
    char previous[ALIAS_NAME_MAX + 2];
    const char *rest;
    const char *val;
    int rounds;

    previous[0] = '\0';

    for (rounds = 0; rounds < 8; rounds++) {
        if (!first_word(line, word, (int)sizeof(word), &rest)) return;

        /* `alias ls='ls -F'` must expand once and stop. Comparing
         * against the name replaced LAST round is what stops it,
         * because the expansion legitimately begins with that name. */
        if (previous[0] && strcmp(word, previous) == 0) return;

        val = alias_get(word);
        if (!val) return;

        if ((int)(strlen(val) + strlen(rest) + 1) > (int)sizeof(build)) return;
        strcpy(build, val);
        strcat(build, rest);
        if ((int)strlen(build) >= cap) return;      /* would not fit */
        strcpy(line, build);

        copy_into(previous, ALIAS_NAME_MAX, word);
    }
}
