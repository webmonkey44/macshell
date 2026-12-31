/*
 * script.c -- see script.h.
 *
 * The executor is line-based and recursive: run_block() walks a range
 * of lines, and when it meets `if`, `while` or `for` it finds the
 * matching terminator and recurses on the body. Matching is done by
 * counting nesting, so an `if` inside a `while` inside a `for` behaves.
 */

#include "script.h"
#include "shell.h"
#include "shellfs.h"
#include "vars.h"
#include "commands.h"
#include "shpool.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

/* ---- positional parameters ---------------------------------------- */

#define PARAM_MAX 9
/* Parameters live in an arena and are referenced by pointer, so a call
 * frame saves 9 pointers, a count and an arena mark -- 44 bytes --
 * instead of copying 9 x 128 bytes of text. With eight frames that is
 * 352 bytes rather than 9 KB, which is the whole reason functions fit. */
/* Depth limits. Kept modest because run_block() recurses, and the
 * Classic Mac application stack is small -- a runaway recursion
 * there crashes the machine rather than raising an error. */
#define CALL_DEPTH 8
#define PARAM_POOL 1024
static char  gParamPool[PARAM_POOL];
static int   gParamPoolUsed;
static char *gParams[PARAM_MAX];
static int   gParamCount;

typedef struct {
    char *saved[PARAM_MAX];
    int   count;
    int   mark;                   /* arena high-water to restore */
} Frame;
static Frame gFrames[CALL_DEPTH];
static int   gCallDepth;
/* $0 is the script being run, and reverts to the shell's own name once
 * it finishes -- so an error message always names the right thing. */
static char gName[VAR_VAL_MAX + 1] = "macsh";

const char *script_name(void) { return gName; }

const char *script_param(int n) {
    if (n < 1 || n > gParamCount || n > PARAM_MAX) return NULL;
    return gParams[n - 1];
}
int script_param_count(void) { return gParamCount; }

void script_set_params(int argc, char **argv) {
    int i;
    gParamCount = 0;
    for (i = 1; i < argc && i <= PARAM_MAX; i++) {
        int n = (int)strlen(argv[i]) + 1;
        if (gParamPoolUsed + n > PARAM_POOL) break;   /* silently bounded */
        gParams[gParamCount++] = gParamPool + gParamPoolUsed;
        memcpy(gParamPool + gParamPoolUsed, argv[i], (size_t)n);
        gParamPoolUsed += n;
    }
}

void script_shift(int n) {
    int i;
    if (n < 1) n = 1;
    if (n > gParamCount) n = gParamCount;
    /* Pointers, so shifting is a pointer move rather than a copy. */
    for (i = 0; i + n < gParamCount; i++) gParams[i] = gParams[i + n];
    gParamCount -= n;
}

/* ---- exit ---------------------------------------------------------- */

static int gExiting, gExitStatus;
int  script_exiting(void)     { return gExiting; }
void script_clear_exit(void)  { gExiting = 0; }
int  script_exit_status(void) { return gExitStatus; }

/* ---- loading -------------------------------------------------------- */

/* A Script is a VIEW over line storage, not the storage itself. That
 * lets a function body -- which lives in its own small pool -- be
 * executed by the same run_block() without copying it into another
 * 8K structure. */
typedef struct {
    char **lines;                 /* one pointer per line, into the pool */
    int    count;
} Script;

/* Script TEXT comes from the shared pool, taken a line at a time, so a
 * twenty-line script costs about 500 bytes instead of reserving 8 KB.
 * Only the pointer tables are fixed, and they are small.
 *
 * The lifetimes nest exactly -- an outer script outlives the inner one
 * it calls -- which is why a stack pool suits this and a free list
 * would be wasted machinery. */
static char  *gScriptLines[SCRIPT_DEPTH][SCRIPT_LINES];
static Script gScripts[SCRIPT_DEPTH];
static int    gScriptMark[SCRIPT_DEPTH];
static int    gDepth;

/* ---- functions ------------------------------------------------------
 *
 * A function costs a name and a line range. The BODY is copied once
 * into a shared pool -- it has to be, because the script that defined
 * it may finish and have its buffer reused -- but nothing is copied
 * per CALL, and a call frame is 44 bytes rather than the 1.1 KB it
 * would take to save the positional parameters by value.
 *
 * That is the same arrangement small Unix shells have always used, and
 * it is why SVR2's Bourne shell could afford functions on a PDP-11.
 */
#define FUNC_MAX      16
#define FUNC_NAME_MAX 15
#define FUNC_POOL     2048
#define FUNC_LINES    120

typedef struct {
    char  name[FUNC_NAME_MAX + 1];
    short first, count;           /* range within the function line table */
    int   used;
} Func;

static Func   gFuncs[FUNC_MAX];
/* Function bodies get their own small bump allocator rather than the
 * shared pool. They must OUTLIVE the script that defined them, and the
 * shared pool is released in strict stack order when a script exits --
 * which would reclaim exactly the bytes a function still needs. A
 * separate 2 KB region is the honest fix; trying to be clever with
 * marks here would be a use-after-free waiting to happen. */
static char   gFuncPool[FUNC_POOL];
static int    gFuncPoolUsed;
static char  *gFuncLinePtr[FUNC_LINES];
static int    gFuncLines;

static Func *func_find(const char *name) {
    int i;
    for (i = 0; i < FUNC_MAX; i++)
        if (gFuncs[i].used && strcmp(gFuncs[i].name, name) == 0) return &gFuncs[i];
    return NULL;
}

static int load(Script *s, const char *path) {
    FILE *fp;
    char line[SH_SCRIPT_LINE + 2];
    int lineno = 0;

    s->count = 0;
    fp = shfs_fopen(path, "r");
    if (!fp) return -1;

    while (s->count < SCRIPT_LINES && shfs_fgets(line, sizeof(line), fp)) {
        int n;
        char *dst;
        char *p = line;
        lineno++;
        n = (int)strlen(p);
        if (n && p[n-1] != '\n' && p[n-1] != '\r' && !feof(fp)) {
            /* fgets would hand back the rest as a second line, which
             * then runs as its own command. Stop instead. */
            fclose(fp);
            sh_outf("sh: %s: line %d is longer than %d characters\n", path, lineno, SH_SCRIPT_LINE);
            return -1;
        }
        while (n && (p[n-1] == '\n' || p[n-1] == '\r')) p[--n] = '\0';
        /* A shebang on the first line is informational on Unix and
         * meaningless here, so skip it rather than trying to run it. */
        if (s->count == 0 && p[0] == '#' && p[1] == '!') continue;
        dst = shpool_alloc(n + 1);
        if (!dst) {                    /* pool exhausted: say so */
            fclose(fp);
            sh_out("sh: script too large for the shell's working memory");
            return -1;
        }
        memcpy(dst, p, (size_t)n);
        dst[n] = '\0';
        s->lines[s->count++] = dst;
    }
    fclose(fp);
    return 0;
}

static const char *line_at(Script *s, int i) {
    if (i < 0 || i >= s->count) return "";
    return s->lines[i];
}

/* ---- helpers -------------------------------------------------------- */

/* First word of a line, for keyword matching. */
static void first_word(const char *line, char *out, int cap) {
    int n = 0;
    while (*line == ' ' || *line == '\t') line++;
    while (*line && *line != ' ' && *line != '\t' && n < cap - 1) out[n++] = *line++;
    out[n] = '\0';
}

static int is_kw(const char *line, const char *kw) {
    char w[16];
    first_word(line, w, sizeof(w));
    return strcmp(w, kw) == 0;
}

/* Finds the line index that closes a block opened at `from`.
 * `openKw`/`closeKw` are the bracketing keywords; `stopKw` (may be
 * NULL) is a mid-block keyword such as `else` to stop at, but only at
 * this nesting level. Returns -1 if unterminated. */
static int find_close(Script *s, int from, int last,
                      const char *openKw, const char *closeKw,
                      const char *stopKw, const char *stopKw2) {
    int depth = 0, i;
    for (i = from + 1; i <= last; i++) {
        const char *l = line_at(s, i);
        if (is_kw(l, openKw)) { depth++; continue; }
        if (is_kw(l, closeKw)) {
            if (depth == 0) return i;
            depth--;
            continue;
        }
        if (depth == 0 && stopKw && is_kw(l, stopKw)) return i;
        if (depth == 0 && stopKw2 && is_kw(l, stopKw2)) return i;
    }
    return -1;
}

/* Runs one plain command line through the normal shell path. */
static int run_one(const char *line) {
    char buf[SH_SCRIPT_LINE + 1];
    strncpy(buf, line, SH_SCRIPT_LINE);
    buf[SH_SCRIPT_LINE] = '\0';
    if (sh_run_line(buf)) { gExiting = 1; gExitStatus = sh_last_status(); }
    return sh_last_status();
}

/* Copies the text of a control-flow line up to its first unquoted ';',
 * which is where the `then` or `do` lives in the one-line form that
 * scripts use constantly:
 *
 *     if [ -f x ]; then        for f in a b c; do
 *
 * Without this the condition would include "; then" and the shell
 * would try to run `then` as a command. Returns non-zero if a trailing
 * keyword was found on the same line. */
static int split_control(const char *in, char *out, int cap, const char *kw) {
    int sq = 0, dq = 0, n = 0;
    const char *p = in;
    while (*p) {
        if (*p == '\\' && p[1]) {
            if (n < cap - 2) { out[n++] = *p; out[n++] = p[1]; }
            p += 2;
            continue;
        }
        if (*p == '\'' && !dq) sq = !sq;
        else if (*p == '"' && !sq) dq = !dq;
        if (*p == ';' && !sq && !dq) break;
        if (n < cap - 1) out[n++] = *p;
        p++;
    }
    out[n] = '\0';
    if (*p == ';') {
        p++;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, kw, strlen(kw)) == 0) return 1;
    }
    return 0;
}

/* Everything after a keyword, e.g. the condition of `if cmd`. */
static const char *after_word(const char *line) {
    while (*line == ' ' || *line == '\t') line++;
    while (*line && *line != ' ' && *line != '\t') line++;
    while (*line == ' ' || *line == '\t') line++;
    return line;
}

static int run_block(Script *s, int first, int last, int nest);
int script_call_function(const char *name, int argc, char **argv);

/* ---- control flow ---------------------------------------------------- */

static int do_if(Script *s, int i, int last, int nest, int *next) {
    int thenAt, elseAt, fiAt, cond, rc = 0;

    /* The whole construct may sit on one line -- "if C; then X; fi" --
     * which scripts use constantly for guards. Handle that here rather
     * than searching following lines for a `fi` that is not there. */
    {
        const char *l = line_at(s, i);
        const char *thenP;
        /* Skip the indentation first. Assuming the line begins with
         * "if" and stepping past three characters chopped the front off
         * every indented guard, so the condition became garbage. */
        while (*l == ' ' || *l == '\t') l++;
        thenP = strstr(l, "; then");
        const char *fiP = strstr(l, "; fi");
        if (thenP && fiP && fiP > thenP) {
            char condBuf[SH_SCRIPT_LINE + 1], body[SH_SCRIPT_LINE + 1];
            int n = (int)(thenP - (l + 3));      /* past "if " */
            if (n < 0) n = 0;
            if (n > SH_SCRIPT_LINE) n = SH_SCRIPT_LINE;
            memcpy(condBuf, l + 3, (size_t)n);
            condBuf[n] = '\0';
            n = (int)(fiP - (thenP + 6));
            if (n < 0) n = 0;
            if (n > SH_SCRIPT_LINE) n = SH_SCRIPT_LINE;
            memcpy(body, thenP + 6, (size_t)n);
            body[n] = '\0';
            *next = i + 1;
            if (run_one(condBuf) == 0) return run_one(body);
            return 0;
        }
    }

    /* `if COND` with `then` either after a ';' on the same line or on
     * the next one; both forms are common. */
    {
        char condBuf[SH_SCRIPT_LINE + 1];
        split_control(after_word(line_at(s, i)), condBuf, sizeof(condBuf), "then");
        cond = run_one(condBuf);
    }

    thenAt = i;
    if (is_kw(line_at(s, i + 1), "then")) thenAt = i + 1;

    fiAt = find_close(s, thenAt, last, "if", "fi", NULL, NULL);
    if (fiAt < 0) { sh_out("sh: syntax error: unterminated if"); *next = last + 1; return 2; }

    elseAt = find_close(s, thenAt, fiAt - 1, "if", "fi", "else", "elif");

    if (cond == 0) {
        rc = run_block(s, thenAt + 1, (elseAt > 0 ? elseAt : fiAt) - 1, nest + 1);
    } else if (elseAt > 0 && is_kw(line_at(s, elseAt), "else")) {
        rc = run_block(s, elseAt + 1, fiAt - 1, nest + 1);
    } else if (elseAt > 0 && is_kw(line_at(s, elseAt), "elif")) {
        /* An elif is just an if starting at that line, which keeps the
         * chain arbitrarily long without extra machinery. The range
         * must INCLUDE the closing fi -- passing fiAt-1 left the
         * recursive call unable to find its own terminator, and every
         * elif reported "unterminated if". */
        int dummy;
        rc = do_if(s, elseAt, fiAt, nest + 1, &dummy);
    }
    *next = fiAt + 1;
    return rc;
}

static int do_while(Script *s, int i, int last, int nest, int *next, int invert) {
    int doAt, doneAt, rc = 0, guard = 0;
    static char cond[SH_SCRIPT_LINE + 1];

    split_control(after_word(line_at(s, i)), cond, sizeof(cond), "do");

    doAt = is_kw(line_at(s, i + 1), "do") ? i + 1 : i;
    doneAt = find_close(s, doAt, last, invert ? "until" : "while", "done", NULL, NULL);
    if (doneAt < 0) { sh_out("sh: syntax error: unterminated while"); *next = last + 1; return 2; }

    for (;;) {
        int test = run_one(cond);
        if (gExiting) break;
        /* `until` is `while` with the sense of the test reversed, which
         * is exactly how POSIX defines it -- no separate machinery. */
        if (invert ? (test == 0) : (test != 0)) break;
        rc = run_block(s, doAt + 1, doneAt - 1, nest + 1);
        if (sh_break_pending())    { sh_set_break(sh_break_pending() - 1); break; }
        if (sh_continue_pending()) { sh_set_continue(sh_continue_pending() - 1); }
        /* A runaway loop on a cooperatively scheduled machine locks the
         * whole Mac, with no way to interrupt it. Cap it. */
        if (++guard > 10000) { sh_out("sh: loop: too many iterations, stopping"); break; }
    }
    *next = doneAt + 1;
    return rc;
}

static int do_for(Script *s, int i, int last, int nest, int *next) {
    char name[VAR_NAME_MAX + 1];
    const char *p = after_word(line_at(s, i));
    char words[SH_SCRIPT_LINE + 1];
    int doAt, doneAt, rc = 0, n = 0;

    while (*p && *p != ' ' && *p != '\t' && n < VAR_NAME_MAX) name[n++] = *p++;
    name[n] = '\0';
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "in", 2) == 0) p += 2;
    while (*p == ' ' || *p == '\t') p++;
    /* stop at the ';' before `do`, or the last word keeps it attached */
    split_control(p, words, sizeof(words), "do");

    doAt = is_kw(line_at(s, i + 1), "do") ? i + 1 : i;
    doneAt = find_close(s, doAt, last, "for", "done", NULL, NULL);
    if (doneAt < 0) { sh_out("sh: syntax error: unterminated for"); *next = last + 1; return 2; }

    {
        char *w = words;
        while (*w && !gExiting) {
            char *e;
            while (*w == ' ' || *w == '\t') w++;
            if (!*w) break;
            e = w;
            while (*e && *e != ' ' && *e != '\t') e++;
            {
                char save = *e;
                *e = '\0';
                var_set(name, w);
                rc = run_block(s, doAt + 1, doneAt - 1, nest + 1);
                *e = save;
                if (sh_break_pending())    { sh_set_break(sh_break_pending() - 1); break; }
                if (sh_continue_pending()) { sh_set_continue(sh_continue_pending() - 1); }
            }
            w = e;
        }
    }
    *next = doneAt + 1;
    return rc;
}

/* case WORD in
 *   pat|pat) commands ;;
 *   *) commands ;;
 * esac
 *
 * Patterns use the same glob matcher as the rest of the shell, and
 * several may be separated by '|'. Only the FIRST matching branch runs,
 * which is what distinguishes case from a chain of ifs. */
static int do_case(Script *s, int i, int last, int nest, int *next) {
    char word[SH_SCRIPT_LINE + 1];
    int esacAt, j, rc = 0, matched = 0;
    const char *p = after_word(line_at(s, i));

    /* `case WORD in`. The subject is read as text rather than run as a
     * command, so it must be expanded explicitly -- otherwise every
     * `case $w in` compares the literal string "$w" and falls to the
     * default branch. */
    {
        char raw[SH_SCRIPT_LINE + 1];
        int n = 0;
        while (*p && *p != ' ' && *p != '\t' && n < SH_SCRIPT_LINE) raw[n++] = *p++;
        raw[n] = '\0';
        sh_expand_word(raw, word, sizeof(word));
    }

    esacAt = find_close(s, i, last, "case", "esac", NULL, NULL);
    if (esacAt < 0) { sh_out("sh: syntax error: unterminated case"); *next = last + 1; return 2; }

    for (j = i + 1; j < esacAt && !matched && !gExiting; j++) {
        const char *l = line_at(s, j);
        const char *close;
        char pats[SH_SCRIPT_LINE + 1];
        int n = 0;

        while (*l == ' ' || *l == '\t') l++;
        if (!*l || *l == '#') continue;
        if (strncmp(l, "in", 2) == 0 && (l[2] == '\0' || l[2] == ' ')) continue;

        close = strchr(l, ')');
        if (!close) continue;                  /* not a pattern line */
        while (l < close && n < SH_SCRIPT_LINE) pats[n++] = *l++;
        pats[n] = '\0';

        /* several patterns, separated by '|' */
        {
            char *q = pats;
            while (*q && !matched) {
                char *bar = strchr(q, '|');
                if (bar) *bar = '\0';
                while (*q == ' ' || *q == '\t') q++;
                {
                    char *e = q + strlen(q);
                    while (e > q && (e[-1] == ' ' || e[-1] == '\t')) *--e = '\0';
                }
                if (sh_fnmatch(q, word)) matched = 1;
                if (!bar) break;
                q = bar + 1;
            }
        }
        if (!matched) continue;

        /* Body: the rest of this line after ')', then following lines
         * until ';;'. */
        {
            const char *body = close + 1;
            int endAt = j;
            while (*body == ' ' || *body == '\t') body++;
            if (*body && strncmp(body, ";;", 2) != 0) run_one(body);
            if (!strstr(line_at(s, j), ";;")) {
                for (endAt = j + 1; endAt < esacAt; endAt++)
                    if (strstr(line_at(s, endAt), ";;")) break;
                rc = run_block(s, j + 1, endAt - 1, nest + 1);
            }
        }
    }
    *next = esacAt + 1;
    return rc;
}

/* Records `name() {` ... `}` starting at line i. The body is copied
 * into the function pool once, because the script buffer that holds it
 * now may be reused later. Returns the line after the closing brace. */
static int func_define(Script *s, int i, int last, const char *name, int *next) {
    Func *f = NULL;
    int j, depth = 0, k;

    for (k = 0; k < FUNC_MAX; k++)
        if (!gFuncs[k].used || strcmp(gFuncs[k].name, name) == 0) { f = &gFuncs[k]; break; }
    if (!f) { sh_out("sh: too many functions"); *next = i + 1; return 2; }

    /* find the matching close brace */
    for (j = i + 1; j <= last; j++) {
        const char *l = line_at(s, j);
        while (*l == ' ' || *l == '\t') l++;
        if (strchr(l, '{') && !strchr(l, '}')) depth++;
        if (l[0] == '}' ) { if (depth == 0) break; depth--; }
    }
    if (j > last) { sh_out("sh: syntax error: unterminated function"); *next = last + 1; return 2; }

    f->used = 1;
    strncpy(f->name, name, FUNC_NAME_MAX);
    f->name[FUNC_NAME_MAX] = '\0';
    f->first = (short)gFuncLines;
    f->count = 0;

    for (k = i + 1; k < j; k++) {
        const char *l = line_at(s, k);
        int n = (int)strlen(l) + 1;
        char *dst;
        if (gFuncLines >= FUNC_LINES) { sh_out("sh: too many function lines"); break; }
        if (gFuncPoolUsed + n > FUNC_POOL) { sh_out("sh: no room for the function body"); break; }
        dst = gFuncPool + gFuncPoolUsed;
        gFuncPoolUsed += n;
        memcpy(dst, l, (size_t)n);
        gFuncLinePtr[gFuncLines++] = dst;
        f->count++;
    }
    *next = j + 1;
    return 0;
}

/* Set by `return`, consumed by the function call below. */
static int gReturning, gReturnStatus;
void sh_set_return(int n) { gReturning = 1; gReturnStatus = n; }

/* Calls a function: push a frame, bind $1.., run the body as its own
 * Script view over the function pool, pop. */
int script_call_function(const char *name, int argc, char **argv) {
    Func *f = func_find(name);
    Script view;
    Frame *fr;
    int i, rc;

    if (!f) return -1;                       /* not a function */
    if (gCallDepth >= CALL_DEPTH) {
        sh_out("sh: function calls nested too deeply");
        return 2;
    }

    fr = &gFrames[gCallDepth++];
    fr->count = gParamCount;
    fr->mark = gParamPoolUsed;
    for (i = 0; i < gParamCount; i++) fr->saved[i] = gParams[i];

    script_set_params(argc, argv);

    view.lines = gFuncLinePtr + f->first;
    view.count = f->count;

    rc = run_block(&view, 0, view.count - 1, 0);

    if (gReturning) { rc = gReturnStatus; gReturning = 0; }

    gCallDepth--;
    gParamCount = fr->count;
    gParamPoolUsed = fr->mark;
    for (i = 0; i < fr->count; i++) gParams[i] = fr->saved[i];
    return rc;
}

/* ---- the block executor ---------------------------------------------- */

static int run_block(Script *s, int first, int last, int nest) {
    int i = first, rc = 0;
    if (nest > SCRIPT_NEST) {
        sh_out("sh: nested too deeply");
        return 2;
    }
    while (i <= last && !gExiting) {
        /* break/continue unwind out of the enclosing block; the loop
         * that owns them decrements the count. */
        if (sh_break_pending() || sh_continue_pending()) break;
        if (gReturning) break;               /* unwind out of the function */
        const char *l = line_at(s, i);
        const char *t = l;
        int next = i + 1;

        while (*t == ' ' || *t == '\t') t++;
        if (!*t || *t == '#') { i = next; continue; }

        /* name() {  -- a function definition */
        {
            const char *paren = strchr(t, '(');
            if (paren && paren[1] == ')' && strchr(t, '{')) {
                char nm[FUNC_NAME_MAX + 1];
                int n = 0;
                const char *q = t;
                while (q < paren && *q != ' ' && *q != '\t' && n < FUNC_NAME_MAX)
                    nm[n++] = *q++;
                nm[n] = '\0';
                if (n) { rc = func_define(s, i, last, nm, &next); i = next; continue; }
            }
        }

        if      (is_kw(t, "if"))    rc = do_if(s, i, last, nest, &next);
        else if (is_kw(t, "while")) rc = do_while(s, i, last, nest, &next, 0);
        else if (is_kw(t, "until")) rc = do_while(s, i, last, nest, &next, 1);
        else if (is_kw(t, "for"))   rc = do_for(s, i, last, nest, &next);
        else if (is_kw(t, "case"))  rc = do_case(s, i, last, nest, &next);
        else if (is_kw(t, "then") || is_kw(t, "do")   || is_kw(t, "done") ||
                 is_kw(t, "fi")   || is_kw(t, "else") || is_kw(t, "esac") ||
                 is_kw(t, "in")   || strcmp(t, ";;") == 0) {
            /* stray block keyword; the matching constructs consume
             * their own, so anything reaching here is harmless noise */
        }
        else rc = run_one(t);

        i = next;
    }
    return rc;
}

/* ---- entry point ------------------------------------------------------ */

int script_run(const char *path, int argc, char **argv, int keepParams) {
    Script *s;
    char *saved[PARAM_MAX];
    int savedCount = 0, rc, i;
    char resolved[SH_PATH_MAX + 1];

    if (gDepth >= SCRIPT_DEPTH) {
        sh_out("sh: scripts nested too deeply");
        return 2;
    }

    sh_resolve(path, resolved, sizeof(resolved));
    s = &gScripts[gDepth];
    s->lines = gScriptLines[gDepth];
    gScriptMark[gDepth] = shpool_mark();
    if (load(s, resolved) != 0) {
        shpool_release(gScriptMark[gDepth]);
        return 127;
    }

    if (!keepParams) {
        savedCount = gParamCount;
        for (i = 0; i < gParamCount; i++) saved[i] = gParams[i];
        script_set_params(argc, argv);
    }
    {
        static char savedName[SCRIPT_DEPTH][VAR_VAL_MAX + 1];
        strncpy(savedName[gDepth], gName, VAR_VAL_MAX);
        savedName[gDepth][VAR_VAL_MAX] = '\0';
        strncpy(gName, path, VAR_VAL_MAX);
        gName[VAR_VAL_MAX] = '\0';
        gDepth++;
        rc = run_block(s, 0, s->count - 1, 0);
        gDepth--;
        strncpy(gName, savedName[gDepth], VAR_VAL_MAX);
        gName[VAR_VAL_MAX] = '\0';
    }

    if (gExiting) { rc = gExitStatus; gExiting = 0; }

    if (!keepParams) {
        gParamCount = savedCount;
        for (i = 0; i < savedCount; i++) gParams[i] = saved[i];
    }
    shpool_release(gScriptMark[gDepth]);
    return rc;
}
