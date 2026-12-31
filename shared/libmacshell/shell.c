/*
 * shell.c -- parsing, globbing, redirection, dispatch and history.
 * See shell.h for the design notes. Commands themselves live in
 * commands.c.
 */

#include "shell.h"
#include "commands.h"
#include "procfs.h"
#include "vars.h"
#include "script.h"
#include "shpool.h"
#include "shrc.h"
#include "shalias.h"
#include "shellfs.h"
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>

/* ---- state (all static; the shell allocates nothing) -------------- */

/* Every other core library in this project defines debugOn -- see
 * adventure_core.c, wump_core.c, spirhunt_core.c. libnativeui's
 * transcript widget references it through dlog_write_chk(), so an app
 * built on macshell_core plus nativeui had nothing to resolve it
 * against and failed at link. It is defined here for the same reason
 * and in the same way. */
int debugOn = 0;

static char gCwd[SH_PATH_MAX + 1] = "/";
/* History is a ring of pointers into a small text ring, rather than 24
 * fixed 256-byte slots. Typed commands average a dozen characters, so
 * the old table reserved 6 KB to hold perhaps 300 bytes of text. */
#define HIST_POOL 4096
static char gHistPool[HIST_POOL];
static int  gHistPoolUsed;
static char *gHistory[SH_HISTORY];
static int  gHistCount;          /* total ever entered */
static int  gStatus;

/* One shared scratch line, reused by the tokenizer. Argument pointers
 * point into it, so it must outlive the command -- hence static rather
 * than a local. */
static char gLine[SH_MAX_LINE + 1];
/* Glob results are pointers into the shared pool, taken at the exact
 * length each name needs. The old fixed table reserved 32 x 256 bytes
 * so that 32 maximum-length paths could coexist -- 8 KB permanently,
 * for something that is usually a handful of short filenames. */
static char *gGlobBuf[SH_GLOB_MAX];

int sh_last_status(void) { return gStatus; }

static ShReadFn gReader;
static ShClearFn gClear;

void sh_set_clear(ShClearFn fn) { gClear = fn; }
int  sh_clear_screen(void) {
    if (!gClear) return 0;
    gClear();
    return 1;
}
void sh_set_reader(ShReadFn fn) { gReader = fn; }
int  sh_read_line(char *buf, int cap) {
    if (!gReader) return 0;
    return gReader(buf, cap);
}

int sh_history_count(void) {
    return gHistCount < SH_HISTORY ? gHistCount : SH_HISTORY;
}

const char *sh_history_get(int index) {
    int n = sh_history_count();
    int start;
    if (index < 0 || index >= n) return NULL;
    start = gHistCount <= SH_HISTORY ? 0 : gHistCount % SH_HISTORY;
    return gHistory[(start + index) % SH_HISTORY];
}

const char *sh_history_recall(int offset) {
    int n = sh_history_count();
    if (offset < 1 || offset > n) return NULL;
    return sh_history_get(n - offset);
}

static void history_add(const char *line) {
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return;                         /* never record blank lines */
    /* Nor an immediate repeat -- bash's ignoredups, which matters more
     * here because the ring is only 24 deep. */
    if (gHistCount > 0) {
        const char *last = sh_history_recall(1);
        if (last && strcmp(last, p) == 0) return;
    }
    {
        /* Wrap the text ring when the next entry will not fit. Older
         * entries are overwritten, which is exactly what the pointer
         * ring already does, so the two stay consistent. */
        int n = (int)strlen(p) + 1;
        char *dst;
        if (n > HIST_POOL) n = HIST_POOL;
        if (gHistPoolUsed + n > HIST_POOL) gHistPoolUsed = 0;
        dst = gHistPool + gHistPoolUsed;
        gHistPoolUsed += n;
        memcpy(dst, p, (size_t)n - 1);
        dst[n - 1] = '\0';
        gHistory[gHistCount % SH_HISTORY] = dst;
        gHistCount++;
    }
}

/* ---- paths -------------------------------------------------------- */

const char *sh_cwd(void) { return gCwd; }

void sh_set_cwd(const char *p) {
    strncpy(gCwd, p, SH_PATH_MAX);
    gCwd[SH_PATH_MAX] = '\0';
}

/* Joins a possibly-relative path onto the cwd and normalises "." and
 * ".." the way a Unix shell does, so "cd ../x" behaves. */
void sh_resolve(const char *in, char *out, int cap) {
    char tmp[SH_PATH_MAX * 2 + 2];
    char *seg, *save;
    char parts[24][SH_NAME_MAX + 1];
    int n = 0, i, len = 0;

    if (!in || !*in) { strncpy(out, gCwd, (size_t)cap); out[cap-1]='\0'; return; }

    if (in[0] == '/') snprintf(tmp, sizeof(tmp), "%s", in);
    else if (strcmp(gCwd, "/") == 0) snprintf(tmp, sizeof(tmp), "/%s", in);
    else snprintf(tmp, sizeof(tmp), "%s/%s", gCwd, in);

    for (seg = tmp, save = tmp; ; seg++) {
        if (*seg == '/' || *seg == '\0') {
            char c = *seg;
            *seg = '\0';
            if (save[0] && strcmp(save, ".") != 0) {
                if (strcmp(save, "..") == 0) { if (n > 0) n--; }
                else if (n < 24) {
                    strncpy(parts[n], save, SH_NAME_MAX);
                    parts[n][SH_NAME_MAX] = '\0';
                    n++;
                }
            }
            save = seg + 1;
            if (!c) break;
        }
    }
    out[0] = '\0';
    if (n == 0) { strncpy(out, "/", (size_t)cap); return; }
    for (i = 0; i < n; i++) {
        int need = 1 + (int)strlen(parts[i]);
        if (len + need >= cap) break;
        out[len++] = '/';
        strcpy(out + len, parts[i]);
        len += (int)strlen(parts[i]);
    }
    out[len] = '\0';
}

/* $PS1, expanded the way a modern shell does.
 *
 *   \w  the working directory      \W  just its last component
 *   \u  $USER, or "mac"            \h  $HOST, or "macintosh"
 *   \$  a literal $                \n  newline
 *   \e  escape, so "\e[37m\e[40m" is white on black
 *   \\  a literal backslash
 *
 * COLOUR GOES IN AS ORDINARY ANSI, deliberately. The shell already
 * emits ANSI for `ls` and `grep`, every frontend already renders or
 * strips it, and a machine with no Color QuickDraw already ignores it
 * -- so a coloured prompt needs no new path through any of that, and
 * degrades to plain text by itself. It also means the escapes people
 * already know work unchanged.
 *
 * An unset PS1 gives the prompt this shell has always had, so nothing
 * changes for anyone who never sets it. */
#define PS1_DEFAULT "\\w $ "

/* Expands one PS1 string. Separate from sh_prompt() so the `prompt`
 * command can show what a preset would actually look like, with this
 * machine's directory and colours, rather than printing the escape
 * codes and leaving the user to imagine it. */
void sh_expand_ps1(const char *ps1, char *out, int cap) {
    const char *s;
    int n = 0;

    if (!ps1 || !*ps1) ps1 = PS1_DEFAULT;
    if (cap < 2) { if (cap > 0) out[0] = '\0'; return; }

    for (s = ps1; *s && n < cap - 2; s++) {
        if (*s != '\\') { out[n++] = *s; continue; }
        s++;
        switch (*s) {
        case 'w': {
            const char *c = gCwd;
            while (*c && n < cap - 2) out[n++] = *c++;
            break;
        }
        case 'W': {
            const char *c = strrchr(gCwd, '/');
            c = (c && c[1]) ? c + 1 : gCwd;
            while (*c && n < cap - 2) out[n++] = *c++;
            break;
        }
        case 'u': {
            const char *c = var_get("USER");
            if (!c || !*c) c = "mac";
            while (*c && n < cap - 2) out[n++] = *c++;
            break;
        }
        case 'h': {
            const char *c = var_get("HOST");
            if (!c || !*c) c = "macintosh";
            while (*c && n < cap - 2) out[n++] = *c++;
            break;
        }
        case 'e':  out[n++] = '\033'; break;
        case 'n':  out[n++] = '\n';   break;
        case '$':  out[n++] = '$';    break;
        case '\\': out[n++] = '\\';   break;
        case '\0': out[n++] = '\\'; s--; break;   /* trailing backslash */
        default:   out[n++] = *s;     break;
        }
    }
    out[n] = '\0';
}

const char *sh_prompt(void) {
    static char out[SH_PATH_MAX * 2 + 8];
    sh_expand_ps1(var_get("PS1"), out, (int)sizeof(out));
    return out;
}

/* ---- globbing ----------------------------------------------------- */

/* fnmatch-style matching for * and ?, which is what the shell needs and
 * all it needs; character classes are not worth the code size here. */
int sh_fnmatch(const char *pat, const char *s) {
    while (*pat) {
        if (*pat == '*') {
            pat++;
            if (!*pat) return 1;
            while (*s) { if (sh_fnmatch(pat, s)) return 1; s++; }
            return sh_fnmatch(pat, s);
        }
        if (!*s) return 0;
        if (*pat != '?' && *pat != *s) return 0;
        pat++; s++;
    }
    return *s == '\0';
}

static int has_glob(const char *s) {
    for (; *s; s++) if (*s == '*' || *s == '?') return 1;
    return 0;
}

/* Expands one pattern against a directory, appending to argv.
 * Returns the number appended; 0 means no match, and the caller then
 * keeps the pattern literally -- which is what sh and bash do. */
static int glob_expand(const char *pat, char **argv, int argc, int max) {
    char dir[SH_PATH_MAX + 1], resolved[SH_PATH_MAX + 1];
    const char *base;
    const char *slash = strrchr(pat, '/');
    ShDir d;
    ShDirEnt e;
    int added = 0;

    if (slash) {
        int n = (int)(slash - pat);
        if (n > SH_PATH_MAX) n = SH_PATH_MAX;
        memcpy(dir, pat, (size_t)n);
        dir[n] = '\0';
        base = slash + 1;
    } else {
        strcpy(dir, ".");
        base = pat;
    }
    sh_resolve(dir, resolved, sizeof(resolved));
    if (shfs_opendir(resolved, &d) != 0) return 0;

    while (added < SH_GLOB_MAX && argc + added < max && shfs_readdir(&d, &e)) {
        if (e.name[0] == '.' && base[0] != '.') continue;   /* hidden */
        if (strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0) continue;
        if (!sh_fnmatch(base, e.name)) continue;
        {
            char tmp[SH_PATH_MAX + 1];
            char *dst;
            int n;
            if (slash) snprintf(tmp, sizeof(tmp), "%s/%s", dir, e.name);
            else { strncpy(tmp, e.name, SH_PATH_MAX); tmp[SH_PATH_MAX] = '\0'; }
            n = (int)strlen(tmp) + 1;
            dst = shpool_alloc(n);
            if (!dst) break;               /* out of room: stop expanding */
            memcpy(dst, tmp, (size_t)n);
            gGlobBuf[added] = dst;
            argv[argc + added] = dst;
            added++;
        }
    }
    shfs_closedir(&d);
    return added;
}

/* ---- expansion ------------------------------------------------------
 *
 * Expansion happens INSIDE the tokenizer rather than as a pass over the
 * whole line, because POSIX quoting decides whether it happens at all:
 * "$X" expands, '$X' does not. An earlier version expanded the line up
 * front and so wrongly expanded inside single quotes.
 *
 * Words are built into an arena rather than in place, since an
 * expansion can make a word longer than the text it came from.
 */

static char gArena[4096];      /* words of one line, expanded */
static int  gArenaUsed;
static int  gArenaOver;        /* a word did not fit: the line must not run */

/* Used as a stack: a line takes what its words need and gives it back
 * when its command returns (sh_run_line_one), so lines run from inside
 * a line keep the outer words intact. It used to wrap around when
 * full instead, which cut a word every 4 KB of words and ran the
 * command with it: a long rm -r path could lose its end. */
static char *arena_start(void) {
    return gArena + gArenaUsed;
}
static void arena_put(char c) {
    if (gArenaUsed < (int)sizeof(gArena) - 1) gArena[gArenaUsed++] = c;
    else gArenaOver = 1;
}
static void arena_puts(const char *s) {
    while (s && *s) arena_put(*s++);
}
static char *arena_finish(char *start) {
    arena_put('\0');
    return start;
}

/* Special parameters, which are computed rather than stored. */
static const char *special_param(char c) {
    static char buf[24];
    switch (c) {
        case '?': sprintf(buf, "%d", gStatus); return buf;
        case '$': sprintf(buf, "%ld", procfs_self_pid()); return buf;
        case '0': return script_name();   /* the script, when one is running */
        case '#': sprintf(buf, "%d", script_param_count()); return buf;
        default:
            /* $1..$9 -- meaningful now that scripts can be run */
            if (c >= '1' && c <= '9') {
                const char *v = script_param(c - '0');
                return v ? v : "";
            }
            return NULL;
    }
}

/* Evaluates an arithmetic expression: + - * / % and parentheses, with
 * bare words taken as variable names. Recursive descent, because
 * precedence written by hand is where these go wrong. */
static long arith_expr(const char **p);

static long arith_primary(const char **p) {
    const char *s = *p;
    long v = 0;
    while (*s == ' ') s++;
    if (*s == '(') {
        s++;
        *p = s;
        v = arith_expr(p);
        s = *p;
        while (*s == ' ') s++;
        if (*s == ')') s++;
        *p = s;
        return v;
    }
    if (*s == '-') { s++; *p = s; return -arith_primary(p); }
    if (*s == '$') s++;                       /* $N inside (( )) is optional */
    if (isdigit((unsigned char)*s)) {
        while (isdigit((unsigned char)*s)) v = v * 10 + (*s++ - '0');
        *p = s;
        return v;
    }
    {   /* a variable name */
        char name[VAR_NAME_MAX + 1];
        int n = 0;
        while (*s && (isalnum((unsigned char)*s) || *s == '_') && n < VAR_NAME_MAX)
            name[n++] = *s++;
        name[n] = '\0';
        *p = s;
        if (!n) return 0;
        {
            const char *val = var_get(name);
            return val ? atol(val) : 0;
        }
    }
}

static long arith_term(const char **p) {
    long v = arith_primary(p);
    for (;;) {
        const char *s = *p;
        while (*s == ' ') s++;
        if (*s == '*' || *s == '/' || *s == '%') {
            char op = *s++;
            long r;
            *p = s;
            r = arith_primary(p);
            if      (op == '*') v *= r;
            else if (r == 0)    v = 0;        /* divide by zero yields 0
                                               * rather than trapping */
            else if (op == '/') v /= r;
            else                v %= r;
            continue;
        }
        break;
    }
    return v;
}

static long arith_expr(const char **p) {
    long v = arith_term(p);
    for (;;) {
        const char *s = *p;
        while (*s == ' ') s++;
        if (*s == '+' || *s == '-') {
            char op = *s++;
            long r;
            *p = s;
            r = arith_term(p);
            v = (op == '+') ? v + r : v - r;
            continue;
        }
        break;
    }
    return v;
}

/* Reads a variable reference at *p (which points just past the '$')
 * and appends its expansion to the arena. Handles ${NAME},
 * ${NAME:-word}, :=, :+, :?, and ${#NAME}. */
static void expand_ref(const char **p) {
    const char *s = *p;
    char name[VAR_NAME_MAX + 1];
    int n = 0;

    if (s[0] == '(' && s[1] == '(') {          /* $(( arithmetic )) */
        char num[24];
        long v;
        s += 2;
        v = arith_expr(&s);
        while (*s == ' ') s++;
        if (s[0] == ')' && s[1] == ')') s += 2;
        *p = s;
        sprintf(num, "%ld", v);
        arena_puts(num);
        return;
    }

    if (*s == '{') {
        int wantLen = 0;
        char op = 0;
        char word[VAR_VAL_MAX + 1];
        int w = 0;
        s++;
        if (*s == '#') { wantLen = 1; s++; }
        while (*s && *s != '}' && *s != ':' && n < VAR_NAME_MAX) name[n++] = *s++;
        name[n] = '\0';
        if (*s == ':') { s++; op = *s ? *s++ : 0; }
        while (*s && *s != '}' && w < VAR_VAL_MAX) word[w++] = *s++;
        word[w] = '\0';
        if (*s == '}') s++;
        *p = s;

        {
            const char *val = name[0] ? var_get(name) : NULL;
            if (!val && name[0] && !name[1]) val = special_param(name[0]);

            if (wantLen) {
                char lb[16];
                sprintf(lb, "%d", val ? (int)strlen(val) : 0);
                arena_puts(lb);
                return;
            }
            switch (op) {
                case '-': arena_puts((val && *val) ? val : word); return;
                case '=':
                    if (val && *val) { arena_puts(val); }
                    else { var_set(name, word); arena_puts(word); }
                    return;
                case '+': if (val && *val) arena_puts(word); return;
                case '?':
                    if (val && *val) arena_puts(val);
                    else sh_outf("%s: %s\n", name, word[0] ? word : "parameter null or not set");
                    return;
                default:  arena_puts(val ? val : ""); return;
            }
        }
    }

    /* $@ and $* both expand to the parameters joined by spaces. They
     * differ only inside double quotes, and that distinction needs the
     * per-word array this shell does not carry. */
    if (*s == '@' || *s == '*') {
        int k, total = script_param_count();
        for (k = 1; k <= total; k++) {
            if (k > 1) arena_put(' ');
            arena_puts(script_param(k));
        }
        *p = s + 1;
        return;
    }

    /* $? $$ $0 $# */
    {
        const char *sp = special_param(*s);
        if (sp) { arena_puts(sp); *p = s + 1; return; }
    }

    /* bare $NAME */
    while (*s && (isalnum((unsigned char)*s) || *s == '_') && n < VAR_NAME_MAX)
        name[n++] = *s++;
    name[n] = '\0';
    *p = s;
    if (!n) { arena_put('$'); return; }        /* a lone $ is literal */
    arena_puts(var_get(name) ? var_get(name) : "");
}

void sh_expand_word(const char *in, char *out, int cap) {
    char *start = arena_start();
    const char *p = in;
    int n;
    while (*p) {
        if (*p == '\\' && p[1]) { arena_put(p[1]); p += 2; continue; }
        if (*p == '\'') { p++; while (*p && *p != '\'') arena_put(*p++); if (*p) p++; continue; }
        if (*p == '"')  { p++; while (*p && *p != '"') {
                              if (*p == '$') { p++; expand_ref(&p); continue; }
                              arena_put(*p++); } if (*p) p++; continue; }
        if (*p == '$') { p++; expand_ref(&p); continue; }
        arena_put(*p++);
    }
    arena_finish(start);
    n = (int)strlen(start);
    if (n > cap - 1) n = cap - 1;
    memcpy(out, start, (size_t)n);
    out[n] = '\0';
    gArenaUsed = (int)(start - gArena);     /* copied out: give it back */
}

/* ---- tokenizer ---------------------------------------------------- */

/* Splits a line into argv, honouring single and double quotes and
 * backslash escapes, and pulling out > >> and < redirections. */
static int tokenize(char *line, char **argv, int max,
                    const char **outFile, int *append, const char **inFile) {
    int argc = 0;
    char *p = line;

    *outFile = NULL; *inFile = NULL; *append = 0;

    while (*p && argc < max - 1) {
        char *start;
        int quoted = 0;

        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;

        if (*p == '>' || *p == '<') {
            int isOut = (*p == '>');
            p++;
            if (isOut && *p == '>') { *append = 1; p++; }
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '"' || *p == '\'') {         /* > "a name with spaces" */
                char q = *p++;
                start = p;
                while (*p && *p != q) p++;
            } else {
                start = p;
                while (*p && *p != ' ' && *p != '\t') p++;
            }
            if (*p) *p++ = '\0';
            if (isOut) *outFile = start; else *inFile = start;
            continue;
        }

        start = arena_start();
        {
            /* Build the word in the arena, expanding according to the
             * quoting rules: single quotes suppress expansion entirely,
             * double quotes allow it but suppress field splitting, and
             * unquoted expansions are split on blanks (POSIX field
             * splitting with the default IFS). */
            int splitHere = 0;
            while (*p) {
                if (*p == '\\' && p[1]) { arena_put(p[1]); p += 2; continue; }
                if (*p == '\'') {
                    quoted = 1;
                    p++;
                    while (*p && *p != '\'') arena_put(*p++);
                    if (*p) p++;
                    continue;
                }
                if (*p == '"') {
                    quoted = 1;
                    p++;
                    while (*p && *p != '"') {
                        if (*p == '\\' && p[1]) { arena_put(p[1]); p += 2; continue; }
                        if (*p == '$') { p++; expand_ref((const char **)&p); continue; }
                        arena_put(*p++);
                    }
                    if (*p) p++;
                    continue;
                }
                if (*p == ' ' || *p == '\t') break;
                if (*p == '$') {
                    int before = gArenaUsed;
                    p++;
                    expand_ref((const char **)&p);
                    /* An unquoted expansion is subject to field
                     * splitting: X="a b"; cmd $X passes two arguments. */
                    if (!quoted) {
                        int k;
                        for (k = before; k < gArenaUsed; k++)
                            if (gArena[k] == ' ' || gArena[k] == '\t') splitHere = 1;
                    }
                    continue;
                }
                arena_put(*p++);
            }
            if (*p) p++;
            arena_finish(start);

            if (splitHere) {
                /* Break the finished word on blanks into several argv
                 * entries, in place. */
                char *q = start;
                int emitted = 0;
                while (*q && argc < max - 1) {
                    while (*q == ' ' || *q == '\t') *q++ = '\0';
                    if (!*q) break;
                    argv[argc++] = q;
                    emitted++;
                    while (*q && *q != ' ' && *q != '\t') q++;
                }
                if (emitted) continue;
            }
        }

        if (!quoted && has_glob(start)) {
            int n = glob_expand(start, argv, argc, max - 1);
            if (n > 0) { argc += n; continue; }
        }
        argv[argc++] = start;
    }
    argv[argc] = NULL;
    return argc;
}

/* ---- dispatch ----------------------------------------------------- */

/* Splits a line on unquoted ';' and runs each part in turn. Needed for
 * the single-line form scripts use constantly -- `if [ ... ]; then` --
 * which without it parses `;` as part of the previous word. */
static int run_separated(const char *line);

int sh_run_line(const char *line) {
    /* Only the outer call splits; the pieces come back through
     * sh_run_line_one() below. */
    return run_separated(line);
}

static int sh_run_line_one(const char *line);

/* Loop control, set by `break` and `continue` and consumed by the
 * script executor's loops. */
static int gBreak, gContinue;
void sh_set_break(int n)    { gBreak = n; }
void sh_set_continue(int n) { gContinue = n; }
int  sh_break_pending(void) { return gBreak; }
int  sh_continue_pending(void) { return gContinue; }
void sh_clear_loop_ctl(void) { gBreak = gContinue = 0; }

static int run_separated(const char *line) {
    /* On the heap: 1 KB a level is too much for a 68k stack, and
     * scripts run lines from inside lines. */
    char *part = malloc(SH_MAX_LINE + 1);
    const char *p = line;
    int sq = 0, dq = 0, n = 0, wantExit = 0, any = 0;

    if (!part) { sh_out("sh: out of memory"); return 0; }
    if (strlen(line) > SH_MAX_LINE) {
        sh_outf("sh: line too long (%d characters, at most %d)\n", (int)strlen(line), SH_MAX_LINE);
        free(part);
        gStatus = 2;
        return 0;
    }

    while (*p) {
        char c = *p++;
        if (c == '\\' && *p) {
            if (n < SH_MAX_LINE - 1) { part[n++] = c; part[n++] = *p; }
            p++;
            continue;
        }
        if (c == '\'' && !dq) sq = !sq;
        else if (c == '"' && !sq) dq = !dq;
        /* && and || short-circuit, evaluated left to right at equal
         * precedence, which is what POSIX specifies. */
        if ((c == '&' || c == '|') && *p == c && !sq && !dq) {
            int wantZero = (c == '&');
            part[n] = '\0';
            p++;
            if (sh_run_line_one(part)) wantExit = 1;
            any = 1;
            n = 0;
            {
                int ok = (gStatus == 0);
                if (ok != wantZero) {
                    /* skip the next command, but keep scanning so a
                     * later separator still runs */
                    int sq2 = 0, dq2 = 0;
                    while (*p) {
                        char d = *p;
                        if (d == '\'' && !dq2) sq2 = !sq2;
                        else if (d == '"' && !sq2) dq2 = !dq2;
                        if (d == ';' && !sq2 && !dq2) { p++; break; }
                        if ((d == '&' || d == '|') && p[1] == d && !sq2 && !dq2) {
                            /* leave it for the next iteration to judge */
                            break;
                        }
                        p++;
                    }
                }
            }
            continue;
        }
        if (c == ';' && !sq && !dq) {
            part[n] = '\0';
            if (sh_run_line_one(part)) wantExit = 1;
            any = 1;
            n = 0;
            continue;
        }
        if (n < SH_MAX_LINE) part[n++] = c;
    }
    part[n] = '\0';
    if (n || !any) {
        if (sh_run_line_one(part)) wantExit = 1;
    }
    free(part);
    return wantExit;
}

static int sh_run_line_words(const char *line);

/* The words of this line live in the arena until its command returns. */
static int sh_run_line_one(const char *line) {
    int mark = gArenaUsed, over = gArenaOver, rc;
    gArenaOver = 0;
    rc = sh_run_line_words(line);
    gArenaUsed = mark;
    gArenaOver = over;
    return rc;
}

static int sh_run_line_words(const char *line) {
    char *argv[SH_MAX_ARGS + SH_GLOB_MAX + 1];
    const char *outFile, *inFile;
    int append, argc;
    /* Glob expansions are allocated from the pool while tokenising and
     * are dead once the command returns -- argv points into them and
     * nothing outlives the call. Without this release every globbed
     * command leaked a few bytes for the rest of the session. */
    int poolMark = shpool_mark();

    history_add(line);

    strncpy(gLine, line, SH_MAX_LINE);
    gLine[SH_MAX_LINE] = '\0';

    /* comments, as in sh */
    {
        char *h = strchr(gLine, '#');
        if (h && (h == gLine || h[-1] == ' ')) *h = '\0';
    }

    /* Aliases, on the LINE rather than on argv, so an alias may carry
     * arguments, quoting and redirection exactly as if typed. Only the
     * first word is considered. */
    alias_expand(gLine, SH_MAX_LINE);

    argc = tokenize(gLine, argv, SH_MAX_ARGS + SH_GLOB_MAX,
                    &outFile, &append, &inFile);
    if (argc == 0) { gStatus = 0; shpool_release(poolMark); return 0; }
    if (gArenaOver) {                   /* never run a cut word */
        sh_out("sh: line too long once expanded; not run");
        gStatus = 2;
        shpool_release(poolMark);
        return 0;
    }

    /* Leading NAME=value assignments, per POSIX 2.9.1. With no command
     * after them they persist; with one, they apply to that command
     * only and are restored afterwards. */
    {
        int nAssign = 0;
        static char savedName[4][VAR_NAME_MAX + 1];
        static char savedVal[4][VAR_VAL_MAX + 1];
        static int  savedHad[4];
        int i;

        while (nAssign < argc) {
            char *eq = strchr(argv[nAssign], '=');
            char nm[VAR_NAME_MAX + 1];
            int len;
            if (!eq || eq == argv[nAssign]) break;
            len = (int)(eq - argv[nAssign]);
            if (len > VAR_NAME_MAX) break;
            memcpy(nm, argv[nAssign], (size_t)len);
            nm[len] = '\0';
            if (!var_name_valid(nm)) break;
            nAssign++;
        }

        if (nAssign > 0 && nAssign == argc) {
            /* assignments only: persistent */
            for (i = 0; i < nAssign; i++) {
                char *eq = strchr(argv[i], '=');
                *eq = '\0';
                var_set(argv[i], eq + 1);
                *eq = '=';
            }
            gStatus = 0;
            shpool_release(poolMark);
            return 0;
        }
        if (nAssign > 0) {
            /* prefix assignments: save, apply, restore after the command */
            int keep = nAssign > 4 ? 4 : nAssign;
            for (i = 0; i < keep; i++) {
                char *eq = strchr(argv[i], '=');
                const char *old;
                *eq = '\0';
                strncpy(savedName[i], argv[i], VAR_NAME_MAX);
                savedName[i][VAR_NAME_MAX] = '\0';
                old = var_get(argv[i]);
                savedHad[i] = old ? 1 : 0;
                if (old) { strncpy(savedVal[i], old, VAR_VAL_MAX); savedVal[i][VAR_VAL_MAX] = '\0'; }
                var_set(argv[i], eq + 1);
                *eq = '=';
            }
            /* argv is an array here, so step past the assignments with
             * a pointer rather than trying to advance it. */
            gStatus = cmd_dispatch(argc - nAssign, argv + nAssign,
                                   outFile, append, inFile);
            for (i = 0; i < keep; i++) {
                if (savedHad[i]) var_set(savedName[i], savedVal[i]);
                else             var_unset(savedName[i]);
            }
            shpool_release(poolMark);
            return 0;
        }
    }

    if (strcmp(argv[0], "exit") == 0 || strcmp(argv[0], "logout") == 0) {
        /* `exit N` sets the status, and with no operand keeps the
         * current one -- POSIX 2.14. A script's exit status has to
         * reach its caller, so this must not silently zero it. */
        if (argc > 1) gStatus = atoi(argv[1]);
        shpool_release(poolMark);
        return 1;
    }

    gStatus = cmd_dispatch(argc, argv, outFile, append, inFile);
    shpool_release(poolMark);
    return 0;
}

void sh_init(void) {
    char cwd[SH_PATH_MAX + 1];
    int created = 0;
    if (shfs_getcwd(cwd, sizeof(cwd)) == 0) sh_set_cwd(cwd);
    gHistCount = 0;
    gStatus = 0;
    sh_out("macshell -- type 'help' for the command list, 'exit' to quit.");

    /* macshellrc, beside the application. Written on the first run so
     * the defaults are visible and editable rather than buried in the
     * program, then sourced every time.
     *
     * Sourced with keepParams = 1, the same way `.` runs a file: it
     * must set variables in THIS shell, not in a child that then
     * discards them. */
    if (!shrc_exists()) created = (shrc_create_default() == 0);
    if (shrc_exists()) {
        char *rcArgv[1];
        rcArgv[0] = (char *)shrc_name();
        script_run(shrc_name(), 1, rcArgv, 1);
        if (created)
            sh_outf("(wrote %s with default settings)\n", shrc_name());
    }

    /* AFTER the startup file is sourced, not before.
     *
     * $RMTRASH is most likely to be set in macshellrc, so reporting it
     * any earlier would announce the default and then quietly do
     * something else -- the same ordering mistake that once had
     * $FONTSIZE reporting 0 while the window showed 9 point.
     *
     * It is worth a line at all because `rm` is the one command here
     * whose behaviour can be configured to differ from what everyone
     * expects it to do, and finding that out afterwards is too late. */
    if (sh_rm_uses_trash())
        sh_out("rm moves files to the Trash ($RMTRASH). "
               "Use `rm --now` to delete instead.");
    else
        sh_out("rm deletes immediately -- there is no Trash and no undo. "
               "Set RMTRASH=yes to change that.");

    sh_out("");
}
