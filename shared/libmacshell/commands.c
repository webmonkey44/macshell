/*
 * commands.c -- the built-in POSIX utilities.
 *
 * Conventions kept deliberately Linux-like:
 *   - options are parsed as clustered single letters ("ls -la"), and
 *     "--" ends option parsing
 *   - an operand of "-" is not special except where noted
 *   - exit status 0 on success, 1 on failure, 2 on usage error
 *   - errors go out as "cmd: operand: reason", the shape coreutils uses
 *
 * MEMORY: one shared 512-byte transfer buffer for every file
 * operation, and no allocation anywhere. cp of a large file streams
 * through it rather than reading the file in.
 */

#include "commands.h"
#include "shell.h"
#include "shellfs.h"
#include "shlaunch.h"
#include "shalias.h"
#include "shproc.h"
#include "shmods.h"
#include "mactrap.h"
#include "shrc.h"
#include "procfs.h"
#include "shcolor.h"
#include "vars.h"
#include "script.h"
#include "shregex.h"
#include "shpool.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <stdarg.h>

#define XFER 512
static char gXfer[XFER];
static char gPathA[SH_PATH_MAX + 1];
static char gPathB[SH_PATH_MAX + 1];

/* Redirection target for the current command, if any. */
static FILE *gRedir;

static void out(const char *s) {
    if (gRedir) { fputs(s, gRedir); fputc('\n', gRedir); }
    else sh_out(s);
}
static void outf(const char *fmt, ...) {
    char buf[SH_MAX_LINE + 81];         /* a full line and some */
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (gRedir) fputs(buf, gRedir);
    else sh_outf("%s", buf);
}
static void err(const char *cmd, const char *op, const char *why) {
    /* Red, but the text alone still says everything -- colour never
     * carries meaning on its own here, because a Mac Plus has no
     * Color QuickDraw to show it with. */
    sh_outf("%s%s: %s: %s%s\n", shc_seq(SHC_RED), cmd, op ? op : "", why,
            shc_seq(SHC_RESET));
}

/* ---- launching applications ----------------------------------------
 *
 * LAUNCHED, NOT LINKED, at least where nano is concerned: nano is
 * GPL-3.0, and loading it into this process -- however the code is
 * packaged, shared library included -- would make macshell a combined
 * work obliged to ship under GPL-3.0. See shlaunch.h and
 * tools/reference/editors/LICENCE-COMPATIBILITY.md.
 */

/* Resolves an optional first argument to a shell path. */
static const char *doc_arg(int argc, char **argv, char *buf, int cap) {
    if (argc < 2) return 0;
    sh_resolve(argv[1], buf, cap);
    return buf;
}

/* nano -- the editor built by this project, beside the shell.
 *
 * THE NAMES ARE THE ONES THE BUILD PRODUCES, read off the disk image
 * rather than guessed: BSD-Games-All.dsk holds "Nano-68k" beside
 * "MacShell-68k" and "MacShellNative-68k" in :68k:, and "Nano-ppc"
 * beside the same two in :PPC:. No ".APPL" -- that is a host-side
 * build artefact and never reaches the volume, though it is tried last
 * in case someone copied a host file across by hand.
 *
 * CASE IS NOT A CONCERN: HFS compares filenames case-insensitively, so
 * "nano-68k" finds "Nano-68k".
 *
 * The running architecture is tried FIRST. Both builds normally live
 * in separate folders, but if someone merges them a PowerPC machine
 * should start the PowerPC editor rather than the 68k one it would
 * merely emulate. */
static int do_nano(int argc, char **argv) {
    static const char *kNames[] = {
#ifdef TARGET_CPU_PPC
        "Nano-ppc", "Nano-68k",
#else
        "Nano-68k", "Nano-ppc",
#endif
        "Nano", "Nano-ppc.APPL", "Nano-68k.APPL"
    };
    const int kCount = (int)(sizeof(kNames) / sizeof(kNames[0]));
    char path[SH_PATH_MAX + 1];
    char why[96];
    const char *doc = doc_arg(argc, argv, path, sizeof(path));
    int i;

    /* nano's 68k build reads its documents from the Segment Loader at
     * launch and cannot see an Apple Event sent afterwards, so it is
     * told through its settings file instead. Written even when there
     * is no document, to clear any stale request. */
    shl_handoff(doc);

    for (i = 0; i < kCount; i++) {
        why[0] = '\0';
        if (shl_launch(kNames[i], doc, why, (int)sizeof(why)) == 0)
            return 0;
        /* Only "not found" is worth trying another name for. If the
         * editor is there and would not start, saying so beats going
         * quiet while five more lookups fail for a different reason. */
        if (strstr(why, "not found") == 0) break;
    }

    shl_handoff(0);                       /* nothing started; take it back */
    err("nano", argc > 1 ? argv[1] : "",
        why[0] ? why : "no Nano application found");
    return 1;
}

/* simpletext / teachtext -- the editor Apple ships.
 *
 * Found by CREATOR through the Desktop Database, not by looking in
 * folders. SimpleText replaced TeachText and kept its signature, so
 * one lookup answers for both, and it is found wherever the user has
 * actually put it. */
static int do_simpletext(int argc, char **argv) {
    char path[SH_PATH_MAX + 1];
    char why[96];
    const char *doc = doc_arg(argc, argv, path, sizeof(path));

    /* Checked BEFORE launching. Without this a misspelled or misquoted
     * name started the editor on nothing and the complaint arrived
     * after a window was already open, which reads as "it ignored my
     * file" rather than "there is no such file". `open` already looked
     * first; this did not. */
    if (doc) {
        ShDirEnt st;
        if (shfs_stat(doc, &st) != 0) {
            err(argv[0], argv[1], "No such file or directory");
            return 1;
        }
        if (st.isDir) {
            err(argv[0], argv[1], "is a folder, not a document");
            return 1;
        }
    }

    why[0] = '\0';
    if (shl_launch_creator('ttxt', doc, why, (int)sizeof(why)) == 0)
        return 0;
    err(argv[0], argc > 1 ? argv[1] : "",
        why[0] ? why : "SimpleText not found");
    return 1;
}

/* open -- hand a document to whatever application owns it.
 *
 * This is what double-clicking does, and it is why there is no list of
 * "other built-in editors" here: the file itself names the program
 * that should open it. A plain TEXT file with no owner installed falls
 * back to SimpleText, which is the reasonable default for text. */

/* alias  -- list them all
 * alias NAME  -- show one
 * alias NAME=VALUE  -- define one
 *
 * tokenize() has already removed the quotes, so `alias ll='ls -la'`
 * arrives as the single argument "ll=ls -la" and needs no unquoting
 * here. */

/* ---- prompt --------------------------------------------------------
 *
 * The prompts people actually meet on Unix, so that setting one is a
 * choice from a list rather than an exercise in remembering escape
 * codes.
 *
 * THE LIST LIVES IN macprompts.json, BESIDE THE APPLICATION, and is
 * read a line at a time when asked for -- the same arrangement, and
 * for the same reasons, as macmodels.json: a table consulted once in a
 * session is not worth keeping resident, and a file can be edited to
 * add a style without rebuilding anything.
 *
 * The built-in list below is a FALLBACK ONLY, for a disk where the
 * file is missing. It is deliberately short: duplicating the whole
 * table here would guarantee the two drift apart, and the failure it
 * covers is "the data file did not ship", not "the user deleted their
 * favourite prompt".
 */
typedef struct { const char *name, *ps1, *note; } PromptStyle;

static const PromptStyle kFallback[] = {
  { "path",  "\\w $ ",              "full path (this shell's default)" },
  { "short", "\\W $ ",              "just the folder name" },
  { "bash",  "\\u@\\h:\\w\\$ ",     "bash on Debian and Ubuntu" },
  { "wob",   "\\e[37m\\e[40m\\w $ \\e[0m", "white on black" },
  { "bare",  "> ",                  "no information at all" }
};
#define N_FALLBACK ((int)(sizeof(kFallback)/sizeof(kFallback[0])))

#define PROMPTS_FILE "macprompts.json"

/* Extracts "key":"text" from one line. The value is taken VERBATIM --
 * nothing is unescaped -- because the shell's own escapes use the same
 * backslashes JSON would claim, and \u here means the user name rather
 * than a unicode escape. macprompts.json says so in its own header.
 * Deliberately not a JSON parser, for the reason machinedb.c gives:
 * one would cost more memory than the data it read. */
static int pf_field(const char *line, const char *key, char *out, int cap) {
    char pat[24];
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
    return 1;
}

/* Calls back for each style in the file. Returns the number seen, or
 * 0 if the file is absent -- which is what sends callers to the
 * fallback. */
static int prompts_each(void (*fn)(const char *name, const char *ps1,
                                   const char *note, void *ctx), void *ctx) {
    FILE *fp = shfs_fopen(PROMPTS_FILE, "r");
    char line[512], name[32], ps1[192], note[96];
    int seen = 0;

    if (!fp) return 0;
    while (shfs_fgets(line, (int)sizeof(line), fp)) {
        /* The header keys all begin with an underscore and carry no
         * "name", so they are skipped without special-casing them. */
        if (!pf_field(line, "name", name, (int)sizeof(name))) continue;
        if (!pf_field(line, "ps1", ps1, (int)sizeof(ps1))) continue;
        if (!pf_field(line, "note", note, (int)sizeof(note))) note[0] = '\0';
        if (fn) fn(name, ps1, note, ctx);
        seen++;
    }
    fclose(fp);
    return seen;
}

typedef struct { const char *want; char *ps1; int cap; int found; } LookupCtx;

static void lookup_cb(const char *name, const char *ps1,
                      const char *note, void *ctx) {
    LookupCtx *c = (LookupCtx *)ctx;
    (void)note;
    if (c->found || strcmp(name, c->want) != 0) return;
    strncpy(c->ps1, ps1, (size_t)c->cap - 1);
    c->ps1[c->cap - 1] = '\0';
    c->found = 1;
}

static void list_cb(const char *name, const char *ps1,
                    const char *note, void *ctx) {
    char shown[SH_PATH_MAX * 2 + 8];
    (void)ctx;
    /* Expanded, not printed raw: the point of a list is to see what
     * you would get, with this machine's own directory. */
    sh_expand_ps1(ps1, shown, (int)sizeof(shown));
    outf("  %-11s %s\n", name, shown);
    if (note[0]) outf("  %-11s (%s)\n", "", note);
}

/* Applies a PS1 and records it in macshellrc, so it survives a
 * restart. Setting the variable without saving would be the more
 * surprising of the two: this is a preference, not a scratch value. */
static int prompt_apply(const char *ps1, int save) {
    var_set("PS1", ps1);
    var_export("PS1");
    if (!save) return 0;
    if (shrc_set_export("PS1", ps1) != 0) {
        err("prompt", shrc_name(), "set for this session, but could not be saved");
        return 1;
    }
    return 0;
}

static int do_prompt(int argc, char **argv) {
    char ps1[192];
    int i;

    if (argc < 2) {
        out("Prompt styles -- 'prompt NAME' to use one, saved in macshellrc.");
        out("");
        if (prompts_each(list_cb, 0) == 0) {
            char shown[SH_PATH_MAX * 2 + 8];
            for (i = 0; i < N_FALLBACK; i++) {
                sh_expand_ps1(kFallback[i].ps1, shown, (int)sizeof(shown));
                outf("  %-11s %s\n", kFallback[i].name, shown);
                outf("  %-11s (%s)\n", "", kFallback[i].note);
            }
            out("");
            outf("  (%s was not found beside the application, so this is\n",
                 PROMPTS_FILE);
            out("   the short built-in list.)");
        }
        out("");
        out("  prompt \"\\w $ \"   set your own; \\w \\W \\u \\h \\$ \\n \\e");
        out("  prompt save      keep the current $PS1 in macshellrc");
        return 0;
    }

    if (!strcmp(argv[1], "save")) {
        const char *cur = var_get("PS1");
        return prompt_apply(cur ? cur : "\\w $ ", 1);
    }

    {
        LookupCtx c;
        c.want = argv[1]; c.ps1 = ps1; c.cap = (int)sizeof(ps1); c.found = 0;
        prompts_each(lookup_cb, &c);
        if (c.found) return prompt_apply(ps1, 1);
    }
    for (i = 0; i < N_FALLBACK; i++)
        if (!strcmp(argv[1], kFallback[i].name))
            return prompt_apply(kFallback[i].ps1, 1);

    /* Not a style name, so it is a prompt. Anything containing a
     * backslash, a space or a $ was plainly meant literally; a bare
     * word that matches nothing is more likely a typo, and saying so
     * beats silently setting the prompt to "bahs". */
    if (strchr(argv[1], '\\') || strchr(argv[1], ' ') || strchr(argv[1], '$'))
        return prompt_apply(argv[1], 1);

    err("prompt", argv[1], "no such style -- run 'prompt' for the list");
    return 1;
}

static int do_alias(int argc, char **argv) {
    int i, rc = 0;

    if (argc < 2) {
        int n = alias_count();
        for (i = 0; i < n; i++) {
            const char *nm = 0, *v = 0;
            if (alias_at(i, &nm, &v) == 0) outf("alias %s='%s'\n", nm, v);
        }
        return 0;
    }

    for (i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (eq) {
            *eq = '\0';
            if (alias_set(argv[i], eq + 1) != 0) {
                err("alias", argv[i], "cannot be defined (bad name, or table full)");
                rc = 1;
            }
            *eq = '=';
        } else {
            const char *v = alias_get(argv[i]);
            if (v) outf("alias %s='%s'\n", argv[i], v);
            else { err("alias", argv[i], "not found"); rc = 1; }
        }
    }
    return rc;
}

static int do_unalias(int argc, char **argv) {
    int i, rc = 0;
    if (argc < 2) { err("unalias", "", "usage: unalias NAME..."); return 1; }
    for (i = 1; i < argc; i++)
        if (alias_unset(argv[i]) != 0) { err("unalias", argv[i], "not found"); rc = 1; }
    return rc;
}

static int do_open(int argc, char **argv) {
    char path[SH_PATH_MAX + 1];
    char why[96];
    unsigned long creator = 0;
    ShDirEnt st;

    if (argc < 2) { err("open", "", "usage: open FILE"); return 1; }
    sh_resolve(argv[1], path, sizeof(path));
    if (shfs_stat(path, &st) != 0) {
        err("open", argv[1], "No such file or directory");
        return 1;
    }

    /* An application opens itself rather than being handed to one. */
    if (shl_is_app(path)) {
        why[0] = '\0';
        if (shl_launch_path(path, 0, why, (int)sizeof(why)) == 0) return 0;
        err("open", argv[1], why);
        return 1;
    }

    why[0] = '\0';
    if (shl_doc_creator(path, &creator) == 0 && creator != 0 &&
        shl_launch_creator(creator, path, why, (int)sizeof(why)) == 0)
        return 0;

    /* No owner, or the owner is not installed. SimpleText reads
     * anything. */
    why[0] = '\0';
    if (shl_launch_creator('ttxt', path, why, (int)sizeof(why)) == 0)
        return 0;

    err("open", argv[1], why[0] ? why : "no application to open it with");
    return 1;
}

/* An application named on the command line, run from wherever the user
 * currently is -- "SimpleText notes.txt" in the folder holding both.
 * Called from the fallthrough below, once a typed name has turned out
 * to name a file rather than a command. */
static int run_local_app(const char *appPath, int argc, char **argv) {
    char doc[SH_PATH_MAX + 1];
    char why[96];
    const char *d = 0;

    if (argc > 1) { sh_resolve(argv[1], doc, sizeof(doc)); d = doc; }
    why[0] = '\0';
    if (shl_launch_path(appPath, d, why, (int)sizeof(why)) == 0) return 0;
    err(argv[0], argc > 1 ? argv[1] : "", why);
    return 1;
}


/* ---- option parsing ---------------------------------------------- */

/* Collects clustered short options into `flags` (a 26+26 bitset via a
 * simple string), stopping at the first non-option or at "--". Returns
 * the index of the first operand. */
static int getopts(int argc, char **argv, const char *valid, char *flags) {
    int i, j;
    flags[0] = '\0';
    for (i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || argv[i][1] == '\0') break;
        if (strcmp(argv[i], "--") == 0) { i++; break; }
        for (j = 1; argv[i][j]; j++) {
            if (strchr(valid, argv[i][j])) {
                char c[2]; c[0] = argv[i][j]; c[1] = '\0';
                if (!strchr(flags, c[0])) strcat(flags, c);
            }
        }
    }
    return i;
}
static int has(const char *flags, char c) { return strchr(flags, c) != NULL; }

/* textutils.c reuses these rather than duplicating them, so the tools
 * there behave identically to the ones here. */
int  getopts_pub(int argc, char **argv, const char *valid, char *flags) {
    return getopts(argc, argv, valid, flags);
}
void tu_out(const char *s) { out(s); }
void tu_outf(const char *fmt, ...) {
    char buf[900];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    outf("%s", buf);
}

/* ---- helpers ------------------------------------------------------ */

static void human(long n, char *buf, int cap) {
    if (n >= 1024L * 1024L) snprintf(buf, (size_t)cap, "%ldM", n / (1024L * 1024L));
    else if (n >= 1024L)    snprintf(buf, (size_t)cap, "%ldK", n / 1024L);
    else                    snprintf(buf, (size_t)cap, "%ld", n);
}

/* A reader over either a real file or a synthetic one.
 *
 * This replaced an open_read() that handed back "the whole content, in
 * your buffer" for anything under /proc. That was fine while every
 * synthetic file was a few hundred bytes of text, and impossible once
 * /proc/<pid>/mem existed: an application's memory partition is
 * megabytes, and there is no buffer to generate it into.
 *
 * So both kinds are read in chunks through one interface, and the
 * callers no longer have two shapes to handle. */
typedef struct {
    FILE         *fp;            /* a real stream, or NULL */
    char          path[SH_PATH_MAX + 1];
    unsigned long off;           /* synthetic: read cursor */
    int           synthetic;
    /* A line at a time is what every caller here wants, and neither
     * source offers it directly -- a synthetic read returns bytes, and
     * binary content has no lines at all. So one buffer is refilled and
     * lines are handed out of it. */
    char          chunk[512];
    int           have, pos;
    int           eof;
} ShReader;

static int sr_open(const char *path, ShReader *r) {
    memset(r, 0, sizeof(*r));
    strncpy(r->path, path, SH_PATH_MAX);
    r->path[SH_PATH_MAX] = '\0';
    if (procfs_is_proc(path)) {
        /* Confirm it is readable now rather than at the first read, so
         * "No such file" is reported where the caller expects it. */
        if (procfs_size(path) < 0) return -1;
        r->synthetic = 1;
        return 0;
    }
    r->fp = shfs_fopen(path, "rb");
    return r->fp ? 0 : -1;
}

static void sr_close(ShReader *r) {
    if (r->fp) { fclose(r->fp); r->fp = NULL; }
}

static void sr_rewind(ShReader *r) {
    r->off = 0; r->have = 0; r->pos = 0; r->eof = 0;
    if (r->fp) rewind(r->fp);
}

/* Refills `chunk`. Returns 0 when there is nothing more. */
static int sr_fill(ShReader *r) {
    int n;
    if (r->eof) return 0;
    if (r->synthetic) {
        n = procfs_pread(r->path, r->off, r->chunk, (int)sizeof(r->chunk));
        if (n <= 0) { r->eof = 1; return 0; }
        r->off += (unsigned long)n;
    } else {
        n = (int)fread(r->chunk, 1, sizeof(r->chunk), r->fp);
        if (n <= 0) { r->eof = 1; return 0; }
    }
    r->have = n; r->pos = 0;
    return 1;
}

/* One line, newline stripped. Returns 1 while there is more.
 *
 * A line longer than `cap` -- or binary content with no newline in it at
 * all, which /proc/<pid>/mem certainly is -- comes out as consecutive
 * full buffers rather than being truncated or looping forever. */
static int sr_gets(ShReader *r, char *buf, int cap) {
    int n = 0;
    for (;;) {
        if (r->pos >= r->have && !sr_fill(r)) break;
        while (r->pos < r->have && n < cap - 1) {
            char c = r->chunk[r->pos++];
            if (c == '\n' || c == '\r') { buf[n] = '\0'; return 1; }
            buf[n++] = c;
        }
        if (n >= cap - 1) break;
    }
    buf[n] = '\0';
    return n > 0;
}

/* ---- ls ----------------------------------------------------------- */

/* Lists one operand. Split out because ls takes MANY operands and an
 * earlier version silently listed only the first -- which globbing
 * makes obvious, since "ls *.txt" then shows one file. */
/* --forked, set for the duration of one `ls`. A long option rather
 * than a letter because the short ones are POSIX's and this is not one
 * of them. Declared here because ls_one() below does the printing. */
static int gLsForked;

static int ls_one(const char *target, const char *flags, int showHeader) {
    ShDir d; ShDirEnt e;
    int col = 0;
    char path[SH_PATH_MAX + 1], sz[16];

    sh_resolve(target, path, sizeof(path));

    {   /* an operand naming a file lists just that file, as ls does */
        ShDirEnt st;
        if (shfs_stat(path, &st) == 0 && !st.isDir) {
            if (has(flags, 'l')) {
                /* The same total as the directory listing above -- a
                 * single named application must not report 0 just
                 * because it was named rather than listed. */
                long total = st.size + st.rsize;
                if (has(flags, 'h')) human(total, sz, sizeof(sz));
                else snprintf(sz, sizeof(sz), "%ld", total);
                outf("- %10s  %s\n", sz, target);
                if (gLsForked) {
                    char a[24], b[24];
                    if (has(flags, 'h')) { human(st.size, a, sizeof(a));
                                           human(st.rsize, b, sizeof(b)); }
                    else { snprintf(a, sizeof(a), "%ld", st.size);
                           snprintf(b, sizeof(b), "%ld", st.rsize); }
                    outf("  %10s  data\n", a);
                    outf("  %10s  rsrc\n", b);
                }
            } else out(target);
            return 0;
        }
    }
    if (shfs_opendir(path, &d) != 0) {
        err("ls", target, "No such file or directory");
        return 1;
    }
    if (showHeader) outf("%s:\n", target);
    while (shfs_readdir(&d, &e)) {
        if (e.name[0] == '.' && !has(flags, 'a') && !has(flags, 'A')) continue;
        if (has(flags, 'A') && (strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0))
            continue;
        if (has(flags, 'l')) {
            /* BOTH FORKS by default, the way the Finder counts.
             *
             * The data fork alone showed every application, font and
             * extension as 0 bytes, because a Macintosh application
             * keeps its code in the resource fork and leaves the data
             * fork empty. --forked breaks the two out for anyone who
             * needs to know which is which. */
            long total = e.size + e.rsize;
            if (has(flags, 'h')) human(total, sz, sizeof(sz));
            else snprintf(sz, sizeof(sz), "%ld", total);
            if (e.isDir)
                outf("d %10s  %s%s%s\n", sz, shc_seq(SHC_BLUE), e.name, shc_seq(SHC_RESET));
            else
                outf("- %10s  %s\n", sz, e.name);
            if (gLsForked && !e.isDir) {
                char a[24], b[24];
                if (has(flags, 'h')) { human(e.size, a, sizeof(a)); human(e.rsize, b, sizeof(b)); }
                else { snprintf(a, sizeof(a), "%ld", e.size);
                       snprintf(b, sizeof(b), "%ld", e.rsize); }
                outf("  %10s  data\n", a);
                outf("  %10s  rsrc\n", b);
            }
        } else if (has(flags, '1')) {
            if (e.isDir) outf("%s%s%s\n", shc_seq(SHC_BLUE), e.name, shc_seq(SHC_RESET));
            else out(e.name);
        } else {
            /* Pad by the NAME length, not the printed length: the
             * escape bytes are invisible but would otherwise eat the
             * column width and ragged the layout. */
            int pad = 20 - (int)strlen(e.name);
            if (pad < 1) pad = 1;
            if (e.isDir) outf("%s%s%s", shc_seq(SHC_BLUE), e.name, shc_seq(SHC_RESET));
            else outf("%s", e.name);
            while (pad-- > 0) outf(" ");
            if (++col == 3) { outf("\n"); col = 0; }
        }
    }
    shfs_closedir(&d);
    if (!has(flags, 'l') && !has(flags, '1') && col) outf("\n");
    return 0;
}

/* Recursive listing. -R was accepted by the option parser and then
 * silently ignored, so `ls -alR` listed only the top level. */
static int ls_recurse(const char *dir, const char *flags) {
    ShDir d;
    ShDirEnt e;
    char path[SH_PATH_MAX + 1], child[SH_PATH_MAX + 1];
    int rc;

    rc = ls_one(dir, flags, 1);
    sh_resolve(dir, path, sizeof(path));
    if (shfs_opendir(path, &d) != 0) return rc;
    while (shfs_readdir(&d, &e)) {
        if (sh_should_stop()) break;
        if (!e.isDir) continue;
        if (strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0) continue;
        if (e.name[0] == '.' && !has(flags, 'a')) continue;
        snprintf(child, sizeof(child), "%s/%s",
                 strcmp(dir, "/") == 0 ? "" : dir, e.name);
        out("");
        ls_recurse(child, flags);
    }
    shfs_closedir(&d);
    return rc;
}

static int do_ls(int argc, char **argv, char *flags) {
    int first, i, rc = 0, nOperands;

    /* Pulled out before getopts, which understands single letters
     * only. The argument is removed by shuffling the rest down, so
     * everything after it is parsed as though it had never been
     * there. */
    gLsForked = 0;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--forked") != 0) continue;
        gLsForked = 1;
        for (; i < argc - 1; i++) argv[i] = argv[i + 1];
        argc--;
        break;
    }
    /* --forked implies -l: there is nowhere to show two numbers in a
     * bare listing, and silently ignoring the flag would be worse. */
    first = getopts(argc, argv, "laA1hR", flags);
    if (gLsForked && !has(flags, 'l')) {
        char *f = flags;
        while (*f) f++;
        *f++ = 'l';
        *f = '\0';
    }
    nOperands = argc - first;

    if (has(flags, 'R')) {
        if (nOperands <= 0) return ls_recurse(".", flags);
        for (i = first; i < argc; i++)
            if (ls_recurse(argv[i], flags)) rc = 1;
        return rc;
    }

    if (nOperands <= 0) return ls_one(".", flags, 0);
    /* A header before each listing only when there is more than one,
     * which is what ls does. */
    for (i = first; i < argc; i++) {
        ShDirEnt st;
        char path[SH_PATH_MAX + 1];
        int isDir;
        sh_resolve(argv[i], path, sizeof(path));
        isDir = (shfs_stat(path, &st) == 0 && st.isDir);
        if (ls_one(argv[i], flags, nOperands > 1 && isDir)) rc = 1;
    }
    return rc;
}

/* ---- cat / head / tail -------------------------------------------- */

/* Prints a file's RESOURCE fork.
 *
 * The fork is raw bytes, not text: resource data is structured, with
 * lengths and type tags between the readable parts. Printable runs are
 * shown and unprintable bytes become '.', which is enough to read the
 * text out of a document that keeps it there while making it obvious
 * that this is not a plain text file.
 *
 * Very short runs are dropped: without that, the type tags and length
 * fields produce a page of two-character fragments that buries the
 * text they surround. */
static int cat_resource_fork(const char *name, int numbered, long *lineNo) {
    char path[SH_PATH_MAX + 1];
    ShRsrc r;
    char line[256];
    int lineLen = 0, runLen = 0;
    long got;

    sh_resolve(name, path, sizeof(path));
    if (shfs_rsrc_open(path, &r) != 0) {
        err("cat", name, "cannot open the resource fork (or there is none)");
        return 1;
    }

    while ((got = shfs_rsrc_read(&r, gXfer, XFER)) > 0) {
        long i;
        for (i = 0; i < got; i++) {
            unsigned char c = (unsigned char)gXfer[i];
            int printable = (c >= 32 && c < 127) || c == '\t';

            if (c == '\r' || c == '\n' || (!printable && runLen == 0)) {
                if (lineLen > 0) {
                    line[lineLen] = '\0';
                    if (numbered) outf("%6ld\t%s\n", ++(*lineNo), line);
                    else out(line);
                    lineLen = 0;
                }
                runLen = 0;
                continue;
            }
            if (!printable) {
                /* end of a readable run */
                if (lineLen > 0 && runLen < 4) lineLen -= runLen;  /* too short to be text */
                if (lineLen > 0) {
                    line[lineLen] = '\0';
                    if (numbered) outf("%6ld\t%s\n", ++(*lineNo), line);
                    else out(line);
                    lineLen = 0;
                }
                runLen = 0;
                continue;
            }
            if (lineLen < (int)sizeof(line) - 1) line[lineLen++] = (char)c;
            runLen++;
            if (lineLen == (int)sizeof(line) - 1) {
                line[lineLen] = '\0';
                if (numbered) outf("%6ld\t%s\n", ++(*lineNo), line);
                else out(line);
                lineLen = 0;
                runLen = 0;
            }
        }
    }
    if (lineLen > 0) {
        line[lineLen] = '\0';
        if (numbered) outf("%6ld\t%s\n", ++(*lineNo), line);
        else out(line);
    }
    shfs_rsrc_close(&r);
    return 0;
}

static int cat_one(const char *name, int numbered, long *lineNo) {
    ShReader r;
    char path[SH_PATH_MAX + 1];

    sh_resolve(name, path, sizeof(path));
    if (sr_open(path, &r) != 0) {
        err("cat", name, "No such file or directory");
        return 1;
    }
    /* One loop for both kinds now. The synthetic case used to be a
     * separate branch that split a whole-content buffer by hand, which
     * could not have worked for a file bigger than the buffer. */
    while (sr_gets(&r, gXfer, XFER)) {
        if (numbered) outf("%6ld\t%s\n", ++(*lineNo), gXfer);
        else out(gXfer);
    }
    sr_close(&r);
    return 0;
}

static int do_cat(int argc, char **argv) {
    char flags[8];
    int i, first, rc = 0, rsrc = 0, numbered;
    long lineNo = 0;

    /* --resourcefork is handled before the short-option parser, which
     * stops at "--". It is spelled in full and has no single-letter
     * form on purpose: -r means recursive elsewhere in this shell, and
     * reusing it here would be a trap. */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--resourcefork") == 0 ||
            strcmp(argv[i], "--rsrc") == 0) {
            int k;
            rsrc = 1;
            for (k = i; k < argc - 1; k++) argv[k] = argv[k + 1];
            argc--;
            i--;
        }
    }

    first = getopts(argc, argv, "n", flags);
    numbered = has(flags, 'n');
    if (first >= argc) { err("cat", "", "no input (stdin is unavailable)"); return 1; }
    for (i = first; i < argc; i++) {
        if (rsrc) { if (cat_resource_fork(argv[i], numbered, &lineNo)) rc = 1; }
        else      { if (cat_one(argv[i], numbered, &lineNo)) rc = 1; }
    }
    return rc;
}

static int do_headtail(int argc, char **argv, int isHead) {
    char flags[8];
    int first = getopts(argc, argv, "n", flags);
    int n = 10, i, rc = 0;
    const char *name = "head";
    if (!isHead) name = "tail";

    /* -n N, and the historical -N form */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) { n = atoi(argv[i+1]); first = i + 2; }
        else if (argv[i][0] == '-' && isdigit((unsigned char)argv[i][1])) { n = atoi(argv[i]+1); first = i + 1; }
    }
    if (first >= argc) { err(name, "", "no input"); return 1; }

    for (; first < argc; first++) {
        char path[SH_PATH_MAX + 1];
        ShReader r;
        int shown = 0;
        long total = 0;
        sh_resolve(argv[first], path, sizeof(path));
        if (sr_open(path, &r) != 0) {
            err(name, argv[first], "No such file or directory"); rc = 1; continue;
        }
        if (isHead) {
            /* head STOPS after n lines, which is what makes it the safe
             * way to look at /proc/<pid>/mem -- the whole partition is
             * megabytes and cat would spray all of it. */
            while (shown < n && sr_gets(&r, gXfer, XFER)) { out(gXfer); shown++; }
        } else {
            /* Two passes rather than a ring buffer: the file may be far
             * larger than the memory we are willing to spend on it. */
            while (sr_gets(&r, gXfer, XFER)) total++;
            sr_rewind(&r);
            while (sr_gets(&r, gXfer, XFER)) {
                if (++shown <= total - n) continue;
                out(gXfer);
            }
        }
        sr_close(&r);
    }
    return rc;
}

/* ---- wc ----------------------------------------------------------- */

static int do_wc(int argc, char **argv) {
    char flags[8];
    int first = getopts(argc, argv, "lwc", flags), i, rc = 0;
    int any = has(flags,'l') || has(flags,'w') || has(flags,'c');
    if (first >= argc) { err("wc", "", "no input"); return 1; }
    for (i = first; i < argc; i++) {
        char path[SH_PATH_MAX + 1];
        FILE *fp; long lines = 0, words = 0, chars = 0;
        int c, prev = 0, inWord = 0;
        sh_resolve(argv[i], path, sizeof(path));
        fp = shfs_fopen(path, "rb");
        if (!fp) { err("wc", argv[i], "No such file or directory"); rc = 1; continue; }
        while ((c = fgetc(fp)) != EOF) {
            chars++;
            /* A line ends in CR (Mac), LF (Unix) or CR LF (DOS). */
            if (c == '\r' || (c == '\n' && prev != '\r')) lines++;
            prev = c;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') inWord = 0;
            else if (!inWord) { inWord = 1; words++; }
        }
        fclose(fp);
        if (!any) outf("%7ld %7ld %7ld %s\n", lines, words, chars, argv[i]);
        else {
            char line[128]; line[0] = '\0';
            if (has(flags,'l')) { char t[24]; sprintf(t,"%7ld ",lines); strcat(line,t); }
            if (has(flags,'w')) { char t[24]; sprintf(t,"%7ld ",words); strcat(line,t); }
            if (has(flags,'c')) { char t[24]; sprintf(t,"%7ld ",chars); strcat(line,t); }
            outf("%s%s\n", line, argv[i]);
        }
    }
    return rc;
}

/* ---- grep ---------------------------------------------------------- */

static int line_matches(const char *pat, const char *line, int icase) {
    /* Real BREs now, not substring matching -- ^ $ . * and bracket
     * expressions all work, which is what people expect of grep. */
    if (!icase) return shre_match(pat, line);
    {
        int i, j;
        for (i = 0; line[i]; i++) {
            for (j = 0; pat[j]; j++) {
                char a = line[i+j], b = pat[j];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
                if (a != b) break;
            }
            if (!pat[j]) return 1;
        }
        /* Case-insensitive still falls back to substring matching: a
         * case-folding regex engine would double its size for a flag
         * that is nearly always used with a plain word. */
        return 0;
    }
}

static int grep_file(const char *pat, const char *name, const char *flags, int showName) {
    char path[SH_PATH_MAX + 1];
    FILE *fp; long ln = 0, count = 0; int found = 0;
    sh_resolve(name, path, sizeof(path));
    fp = shfs_fopen(path, "rb");
    if (!fp) return -1;
    while (shfs_fgets(gXfer, XFER, fp)) {
        size_t l = strlen(gXfer);
        int m;
        while (l && (gXfer[l-1]=='\n'||gXfer[l-1]=='\r')) gXfer[--l]='\0';
        ln++;
        m = line_matches(pat, gXfer, has(flags,'i'));
        if (has(flags,'v')) m = !m;
        if (!m) continue;
        found = 1;
        if (has(flags,'l')) { out(name); break; }
        if (has(flags,'c')) { count++; continue; }
        if (showName && has(flags,'n'))
            outf("%s%s%s:%s%ld%s:%s\n", shc_seq(SHC_MAGENTA), name, shc_seq(SHC_RESET),
                 shc_seq(SHC_GREEN), ln, shc_seq(SHC_RESET), gXfer);
        else if (showName)
            outf("%s%s%s:%s\n", shc_seq(SHC_MAGENTA), name, shc_seq(SHC_RESET), gXfer);
        else if (has(flags,'n'))
            outf("%s%ld%s:%s\n", shc_seq(SHC_GREEN), ln, shc_seq(SHC_RESET), gXfer);
        else
            out(gXfer);
    }
    fclose(fp);
    if (has(flags,'c') && !has(flags,'l')) {
        if (showName) outf("%s%s%s:%ld\n", shc_seq(SHC_MAGENTA), name, shc_seq(SHC_RESET), count);
        else outf("%ld\n", count);
    }
    return found;
}

static int grep_dir(const char *pat, const char *dir, const char *flags) {
    ShDir d; ShDirEnt e; int found = 0;
    char path[SH_PATH_MAX + 1], child[SH_PATH_MAX + 1];
    sh_resolve(dir, path, sizeof(path));
    if (shfs_opendir(path, &d) != 0) return -1;
    while (shfs_readdir(&d, &e)) {
        if (sh_should_stop()) break;
        if (e.name[0] == '.') continue;
        snprintf(child, sizeof(child), "%s/%s", dir, e.name);
        if (e.isDir) { if (grep_dir(pat, child, flags) > 0) found = 1; }
        else if (grep_file(pat, child, flags, 1) > 0) found = 1;
    }
    shfs_closedir(&d);
    return found;
}

static int do_grep(int argc, char **argv) {
    char flags[16];
    int first = getopts(argc, argv, "invlcrR", flags);
    const char *pat;
    int i, found = 0;
    if (first >= argc) { sh_out("usage: grep [-invlcr] PATTERN [FILE...]"); return 2; }
    pat = argv[first++];
    if (first >= argc) { err("grep", "", "no input files"); return 2; }
    for (i = first; i < argc; i++) {
        ShDirEnt st; char path[SH_PATH_MAX + 1];
        int r;
        sh_resolve(argv[i], path, sizeof(path));
        if (shfs_stat(path, &st) == 0 && st.isDir) {
            if (has(flags,'r') || has(flags,'R')) r = grep_dir(pat, argv[i], flags);
            else { err("grep", argv[i], "Is a directory"); continue; }
        } else {
            r = grep_file(pat, argv[i], flags, argc - first > 1);
        }
        if (r < 0) err("grep", argv[i], "No such file or directory");
        else if (r > 0) found = 1;
    }
    return found ? 0 : 1;
}

/* ---- find ---------------------------------------------------------- */

static void find_walk(const char *dir, const char *namePat, char type, int *n) {
    ShDir d; ShDirEnt e;
    char path[SH_PATH_MAX + 1], child[SH_PATH_MAX + 1];
    sh_resolve(dir, path, sizeof(path));
    if (shfs_opendir(path, &d) != 0) return;
    while (shfs_readdir(&d, &e)) {
        if (sh_should_stop()) break;
        if (strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0) continue;
        snprintf(child, sizeof(child), "%s/%s",
                 strcmp(dir, "/") == 0 ? "" : dir, e.name);
        {
            int typeOk = !type || (type == 'd' && e.isDir) || (type == 'f' && !e.isDir);
            int nameOk = !namePat || sh_fnmatch(namePat, e.name);
            if (typeOk && nameOk) { out(child); (*n)++; }
        }
        if (e.isDir) find_walk(child, namePat, type, n);
    }
    shfs_closedir(&d);
}

static int do_find(int argc, char **argv) {
    const char *start = ".", *namePat = NULL;
    char type = 0;
    int i, n = 0, sawStart = 0;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-name") == 0 && i + 1 < argc) namePat = argv[++i];
        else if (strcmp(argv[i], "-type") == 0 && i + 1 < argc) type = argv[++i][0];
        else if (argv[i][0] != '-' && !sawStart) { start = argv[i]; sawStart = 1; }
    }
    find_walk(start, namePat, type, &n);
    return 0;
}

/* ---- file manipulation -------------------------------------------- */

/* The resource fork and the Finder info: without them a copied
 * application has no code and a document no type. Hosts without forks
 * have nothing to copy; that is not an error. */
static int copy_mac_parts(const char *from, const char *to) {
    ShRsrc r, w;
    unsigned char fi[16];
    long n;
    int rc = 0;
    if (shfs_rsrc_open(from, &r) == 0) {
        if (shfs_rsrc_create(to, &w) == 0) {
            while ((n = shfs_rsrc_read(&r, gXfer, XFER)) > 0)
                if (shfs_rsrc_write(&w, gXfer, n) != n) { rc = -1; break; }
            if (n < 0) rc = -1;
            shfs_rsrc_close(&w);
        } else {
            rc = -1;
        }
        shfs_rsrc_close(&r);
    }
    if (shfs_finfo(from, fi, 0) == 0) {
        fi[8] &= (unsigned char)~0x01;      /* kHasBeenInited off: */
        memset(fi + 10, 0, 6);              /* the Finder places it */
        shfs_finfo(to, fi, 1);
    }
    return rc;
}

static int copy_file(const char *from, const char *to) {
    FILE *in = shfs_fopen(from, "rb"), *o;
    size_t n;
    if (!in) return -1;
    o = shfs_fopen(to, "wb");
    if (!o) { fclose(in); return -1; }
    while ((n = fread(gXfer, 1, XFER, in)) > 0) {
        if (fwrite(gXfer, 1, n, o) != n) { fclose(in); fclose(o); return -1; }
    }
    fclose(in); fclose(o);
    return copy_mac_parts(from, to);
}

static int copy_tree(const char *from, const char *to) {
    ShDirEnt st;
    if (shfs_stat(from, &st) != 0) return -1;
    if (!st.isDir) return copy_file(from, to);
    if (shfs_mkdir(to) != 0) { /* may already exist */ }
    {
        ShDir d; ShDirEnt e;
        char a[SH_PATH_MAX + 1], b[SH_PATH_MAX + 1];
        if (shfs_opendir(from, &d) != 0) return -1;
        while (shfs_readdir(&d, &e)) {
            if (sh_should_stop()) break;
            if (strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0) continue;
            snprintf(a, sizeof(a), "%s/%s", from, e.name);
            snprintf(b, sizeof(b), "%s/%s", to, e.name);
            copy_tree(a, b);
        }
        shfs_closedir(&d);
    }
    return 0;
}

static int remove_tree(const char *path) {
    ShDirEnt st;
    if (shfs_stat(path, &st) != 0) return -1;
    if (!st.isDir) return shfs_unlink(path);
    {
        ShDir d; ShDirEnt e;
        char child[SH_PATH_MAX + 1];
        if (shfs_opendir(path, &d) == 0) {
            while (shfs_readdir(&d, &e)) {
                if (sh_should_stop()) break;
                if (strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0) continue;
                snprintf(child, sizeof(child), "%s/%s", path, e.name);
                if (remove_tree(child) == 0) shfs_readdir_removed(&d);
            }
            shfs_closedir(&d);
        }
    }
    return shfs_rmdir(path);
}

static int do_cp(int argc, char **argv) {
    char flags[8];
    int first = getopts(argc, argv, "rR", flags);
    ShDirEnt st;
    if (argc - first < 2) { sh_out("usage: cp [-r] SOURCE... DEST"); return 2; }
    sh_resolve(argv[argc-1], gPathB, sizeof(gPathB));
    {
        int destIsDir = (shfs_stat(gPathB, &st) == 0 && st.isDir);
        int i, rc = 0;
        for (i = first; i < argc - 1; i++) {
            char dst[SH_PATH_MAX + 1];
            sh_resolve(argv[i], gPathA, sizeof(gPathA));
            if (destIsDir) {
                const char *base = strrchr(argv[i], '/');
                snprintf(dst, sizeof(dst), "%s/%s", gPathB, base ? base + 1 : argv[i]);
            } else {
                strncpy(dst, gPathB, SH_PATH_MAX); dst[SH_PATH_MAX] = '\0';
            }
            if (shfs_stat(gPathA, &st) != 0) { err("cp", argv[i], "No such file or directory"); rc = 1; continue; }
            if (st.isDir && !(has(flags,'r') || has(flags,'R'))) {
                err("cp", argv[i], "Is a directory (use -r)"); rc = 1; continue;
            }
            if ((st.isDir ? copy_tree(gPathA, dst) : copy_file(gPathA, dst)) != 0) {
                err("cp", argv[i], "Cannot copy"); rc = 1;
            }
        }
        return rc;
    }
}

static int do_mv(int argc, char **argv) {
    ShDirEnt st;
    int i, rc = 0, destIsDir;
    if (argc < 3) { sh_out("usage: mv SOURCE... DEST"); return 2; }
    sh_resolve(argv[argc-1], gPathB, sizeof(gPathB));
    destIsDir = (shfs_stat(gPathB, &st) == 0 && st.isDir);
    for (i = 1; i < argc - 1; i++) {
        char dst[SH_PATH_MAX + 1];
        sh_resolve(argv[i], gPathA, sizeof(gPathA));
        if (destIsDir) {
            const char *base = strrchr(argv[i], '/');
            snprintf(dst, sizeof(dst), "%s/%s", gPathB, base ? base + 1 : argv[i]);
        } else { strncpy(dst, gPathB, SH_PATH_MAX); dst[SH_PATH_MAX] = '\0'; }
        if (shfs_rename(gPathA, dst) != 0) { err("mv", argv[i], "Cannot move"); rc = 1; }
    }
    return rc;
}

/* Does rm move to the Trash, or delete?
 *
 * $RMTRASH=yes moves; anything else, including unset, deletes. The
 * DEFAULT IS DELETE because that is what `rm` means everywhere else,
 * and someone typing it into a shell has a reasonable expectation about
 * what will happen. The Trash is offered, not imposed.
 *
 * -t forces the Trash for one command, --now forces deletion, so
 * neither setting leaves you unable to ask for the other. */
int sh_rm_uses_trash(void) {
    const char *v = var_get("RMTRASH");
    return (v && (!strcmp(v, "yes") || !strcmp(v, "1") ||
                  !strcmp(v, "on")  || !strcmp(v, "trash")));
}

static int do_rm(int argc, char **argv) {
    char flags[8];
    int first, i, rc = 0;
    int toTrash = sh_rm_uses_trash();

    /* Long options come off before getopts, which reads single letters
     * only. Removing them by shuffling the rest down leaves everything
     * after parsed as though they had never been there. */
    for (i = 1; i < argc; i++) {
        int drop = 0;
        if (!strcmp(argv[i], "--now") || !strcmp(argv[i], "--delete")) {
            toTrash = 0; drop = 1;
        } else if (!strcmp(argv[i], "--trash")) {
            toTrash = 1; drop = 1;
        }
        if (drop) {
            int k;
            for (k = i; k < argc - 1; k++) argv[k] = argv[k + 1];
            argc--; i--;
        }
    }

    first = getopts(argc, argv, "rRft", flags);
    if (has(flags, 't')) toTrash = 1;

    if (first >= argc) {
        if (has(flags,'f')) return 0;          /* rm -f with no operand is silent */
        sh_out("usage: rm [-rft] [--now] FILE..."); return 2;
    }
    for (i = first; i < argc; i++) {
        ShDirEnt st;
        sh_resolve(argv[i], gPathA, sizeof(gPathA));
        if (shfs_stat(gPathA, &st) != 0) {
            if (!has(flags,'f')) { err("rm", argv[i], "No such file or directory"); rc = 1; }
            continue;
        }
        if (st.isDir) {
            if (!(has(flags,'r') || has(flags,'R'))) {
                err("rm", argv[i], "Is a directory"); rc = 1; continue;
            }
            /* A FOLDER GOES TO THE TRASH WHOLE. Moving it is one
             * operation and keeps what is inside it recoverable, which
             * is the entire point of asking for the Trash -- walking it
             * and deleting the contents would defeat that. */
            if (toTrash && shfs_trash(gPathA) == 0) continue;
            if (remove_tree(gPathA) != 0) {
                err("rm", argv[i], "Cannot remove all of it (locked files are left; see unlock)");
                rc = 1;
            }
        } else {
            if (toTrash && shfs_trash(gPathA) == 0) continue;
            /* The Trash was asked for and could not be used. Deleting
             * silently would destroy a file the user expected to be
             * recoverable, so this says so and does NOT delete. */
            if (toTrash) {
                err("rm", argv[i],
                    "could not be moved to the Trash -- use --now to delete it");
                rc = 1;
                continue;
            }
            if (shfs_unlink(gPathA) != 0) {
                if (!has(flags,'f')) {
                    err("rm", argv[i], shfs_lock(gPathA, -1) == 1 ?
                        "File is locked (unlock it first)" : "Cannot remove");
                    rc = 1;
                }
            }
        }
    }
    return rc;
}

static int do_mkdir(int argc, char **argv) {
    char flags[8];
    int first = getopts(argc, argv, "p", flags), i, rc = 0;
    if (first >= argc) { sh_out("usage: mkdir [-p] DIR..."); return 2; }
    for (i = first; i < argc; i++) {
        sh_resolve(argv[i], gPathA, sizeof(gPathA));
        if (has(flags,'p')) {
            /* create each component in turn, ignoring ones that exist */
            char part[SH_PATH_MAX + 1];
            int k;
            for (k = 1; gPathA[k]; k++) {
                if (gPathA[k] != '/') continue;
                memcpy(part, gPathA, (size_t)k); part[k] = '\0';
                shfs_mkdir(part);
            }
            shfs_mkdir(gPathA);
        } else if (shfs_mkdir(gPathA) != 0) {
            if (strchr(gPathA + 1, '/') == NULL)
                err("mkdir", argv[i],
                    "/ lists the mounted disks; create folders inside one");
            else
                err("mkdir", argv[i], "Cannot create directory");
            rc = 1;
        }
    }
    return rc;
}

static int do_rmdir(int argc, char **argv) {
    int i, rc = 0;
    if (argc < 2) { sh_out("usage: rmdir DIR..."); return 2; }
    for (i = 1; i < argc; i++) {
        sh_resolve(argv[i], gPathA, sizeof(gPathA));
        if (shfs_rmdir(gPathA) != 0) { err("rmdir", argv[i], "Cannot remove"); rc = 1; }
    }
    return rc;
}

static int do_touch(int argc, char **argv) {
    int i, rc = 0;
    if (argc < 2) { sh_out("usage: touch FILE..."); return 2; }
    for (i = 1; i < argc; i++) {
        sh_resolve(argv[i], gPathA, sizeof(gPathA));
        if (shfs_touch(gPathA) != 0) {
            /* "/" is the list of mounted disks, not a folder. Saying so
             * is far more use than "Cannot touch". */
            if (strchr(gPathA + 1, '/') == NULL)
                err("touch", argv[i],
                    "/ lists the mounted disks; create files inside one");
            else
                err("touch", argv[i], "Cannot touch");
            rc = 1;
        }
    }
    return rc;
}

/* lock / unlock: the Finder's "Locked" box. */
static int do_lock(int argc, char **argv, int op) {
    int i, rc = 0;
    if (argc < 2) { sh_out(op ? "usage: lock FILE..." : "usage: unlock FILE..."); return 2; }
    for (i = 1; i < argc; i++) {
        sh_resolve(argv[i], gPathA, sizeof(gPathA));
        if (shfs_lock(gPathA, op) < 0) {
            err(argv[0], argv[i], op ? "Cannot lock" : "Cannot unlock");
            rc = 1;
        }
    }
    return rc;
}

/* ---- navigation and misc ------------------------------------------ */

static int do_cd(int argc, char **argv) {
    const char *target = (argc > 1) ? argv[1] : "/";
    ShDirEnt st;
    sh_resolve(target, gPathA, sizeof(gPathA));
    if (shfs_stat(gPathA, &st) != 0 || !st.isDir) {
        /* At the root the likely mistake is a partial disk name, since
         * volumes usually contain spaces: quote them. */
        if (strcmp(sh_cwd(), "/") == 0 && strchr(gPathA + 1, '/') == NULL)
            err("cd", target,
                "no such disk -- try `ls /`, and quote names with spaces");
        else
            err("cd", target, "Not a directory");
        return 1;
    }
    if (!procfs_is_proc(gPathA) && shfs_chdir(gPathA) != 0) {
        err("cd", target, "Cannot change directory");
        return 1;
    }
    sh_set_cwd(gPathA);
    return 0;
}

/* ---- processes -------------------------------------------------------
 *
 * EVERY running application, not just this one. Classic Mac OS has no
 * process IDs; the Process Manager has Process Serial Numbers, and the
 * low word of one identifies a process for its life, so that is what
 * is reported as the pid. See shproc.h.
 *
 * This used to print a single hardcoded line for the shell itself,
 * which was honest at the time -- there was no way to see anything
 * else -- but it meant `ps` said nothing useful on a machine running
 * half a dozen applications.
 */
static int do_ps(int argc, char **argv) {
    ShProcIter it = SHPROC_ITER_INIT;
    ShProcInfo p;
    int wide = (argc > 1 && (!strcmp(argv[1], "-l") || !strcmp(argv[1], "-a")));
    int n = 0;

    if (wide) out("  PID SIGN CODE      SIZE K   FREE K  NAME");
    else      out("  PID   SIZE K  NAME");

    while (shproc_next(&it, &p)) {
        /* The shell marks itself, since "which of these am I" is the
         * first thing anyone wants to know from a process list. */
        const char *mark = p.isSelf ? " *" : "";
        const char *bg   = p.isBackground ? " (background)" : "";
        if (wide) {
            /* Asked for only in the wide listing: each answer means
             * opening an application's resource fork, which is not
             * something plain `ps` should be doing once per process. */
            char arch[12];
            if (shproc_arch(p.pid, arch, (int)sizeof(arch)) != 0)
                strcpy(arch, "?");
            outf("%5ld %-4s %-7s %8ld %8ld  %s%s%s\n", p.pid, p.creator,
                 arch, p.sizeK, p.freeK, p.name, mark, bg);
        }
        else
            outf("%5ld %8ld  %s%s%s\n", p.pid, p.sizeK, p.name, mark, bg);
        n++;
    }
    if (n == 0) out("  (no processes reported)");
    return 0;
}

/* pstree -- the same list, arranged by who launched what.
 *
 * processLauncher is the Process Manager's own record of which process
 * started which, so this is a real tree rather than a guess. Most
 * things are launched by the Finder and sit at one level under it;
 * anything macshell started with `nano` or `simpletext` appears under
 * macshell, which is the useful part.
 *
 * Written as two passes over the list rather than by building a tree in
 * memory: a handful of processes is not worth an allocation, and
 * shproc_next can simply be walked again. */
static void pstree_children(long parent, int depth) {
    ShProcIter it = SHPROC_ITER_INIT;
    ShProcInfo p;
    if (depth > 6) return;              /* a cycle cannot happen, but still */
    while (shproc_next(&it, &p)) {
        if (p.launcher != parent || p.pid == parent) continue;
        outf("%*s%s%s (%ld)\n", depth * 2, "", p.name,
             p.isSelf ? " *" : "", p.pid);
        pstree_children(p.pid, depth + 1);
    }
}

static int do_pstree(void) {
    ShProcIter it = SHPROC_ITER_INIT;
    ShProcInfo p;
    int roots = 0;

    /* A root is anything whose launcher is not itself in the list --
     * the Finder, and anything the system started before it. */
    while (shproc_next(&it, &p)) {
        ShProcIter it2 = SHPROC_ITER_INIT;
        ShProcInfo q;
        int parentPresent = 0;
        while (shproc_next(&it2, &q))
            if (q.pid == p.launcher && q.pid != p.pid) { parentPresent = 1; break; }
        if (parentPresent) continue;
        outf("%s%s (%ld)\n", p.name, p.isSelf ? " *" : "", p.pid);
        pstree_children(p.pid, 1);
        roots++;
    }
    if (roots == 0) out("  (no processes reported)");
    return 0;
}

/* kill -- ASKS a process to quit.
 *
 * There is no way to terminate another application on Classic Mac OS:
 * no signals, no process table to reach into. The only mechanism is the
 * 'quit' Apple Event the Finder sends at shutdown. So this is a polite
 * request, and the message says as much -- an application with an
 * unsaved document will stop and ask the user, which is correct
 * behaviour rather than a failure.
 *
 * A signal number is accepted and ignored so that `kill -9 N` does
 * something sensible instead of treating "-9" as a pid, but it is
 * called out: pretending -9 were forceful would be a lie. */

/* dump -- a hex dump of another application's memory.
 *
 *   dump PID [OFFSET [LENGTH]]
 *
 * READ ONLY, and there is deliberately no write counterpart. Classic
 * Mac OS has one flat address space with no protection between
 * applications, which is what makes reading another process possible at
 * all -- and what makes writing unthinkable, since a stray store would
 * corrupt a running application or the System with nothing to catch it.
 *
 * OFFSET is within the process's partition, not an absolute address.
 * /proc/<pid>/maps reports where that partition actually sits, so the
 * two read together.
 *
 * The range is confined to the partition by shproc_read. That check is
 * a safety requirement rather than a courtesy: an out-of-range read
 * here is a bus error that takes the machine down, not a signal the
 * shell could catch.
 */

/* lsmod -- the system extensions.
 *
 * Active by default, which is the question people actually have; `-a`
 * adds the ones that have been disabled. See shmods.h for what "active"
 * can and cannot mean here -- it is "enabled to load at startup", not
 * "verified running", because Classic Mac OS keeps no record of what
 * actually loaded.
 */
/* --patched -- what has taken over the Toolbox.
 *
 * An extension works by replacing an entry in the trap dispatch table,
 * so this is the one thing about a LOADED extension that is genuinely
 * observable: which Toolbox calls no longer dispatch into ROM.
 *
 * The count is deliberately not called "extensions". System software
 * patches ROM heavily on its own account -- on System 7 a large number
 * is normal -- and nothing records whose patch is whose. The figure is
 * most useful COMPARED, before against after installing something,
 * which is why it is printed as a proportion rather than a verdict.
 *
 * The named calls come from mactrap.c: their trap numbers are the
 * toolchain's own enums, which are Mac-only, and this file is shared
 * with the desktop builds. */
static int lsmod_patched(void) {
    long total = 0, patched = 0;
    int i, named = 0, n;

    if (mac_trap_patch_scan(&total, &patched) != 0) {
        err("lsmod", "--patched",
            "the trap table cannot be read on this build");
        return 1;
    }

    outf("Toolbox traps: %ld of %ld no longer dispatch into ROM\n",
         patched, total);
    out("");
    out("  A patched trap means something has replaced that Toolbox");
    out("  call -- which is how every extension works. It does NOT say");
    out("  who: the System patches heavily itself, and nothing records");
    out("  whose patch is whose. Compare the figure before and after");
    out("  installing something rather than reading it on its own.");
    out("");
    n = mac_trap_watched_count();
    if (n > 0) out("Commonly patched calls:");
    for (i = 0; i < n; i++) {
        const char *nm = "?";
        int p = -1;
        if (mac_trap_watched(i, &nm, &p) != 0) continue;
        outf("  %-14s %s\n", nm, p < 0 ? "unknown" : (p ? "patched" : "ROM"));
        if (p == 1) named++;
    }
    if (n > 0 && named == 0)
        out("  (none of these -- unusual on System 7, worth a second look)");
    return 0;
}

/* --patchedCFM -- of the patched traps, which are PowerPC native.
 *
 * A trap taken over by native code cannot hold PowerPC instructions --
 * the 68k emulator would try to execute them -- so it holds a Mixed
 * Mode routine descriptor whose records name the instruction set. That
 * makes "is this patch native or emulated" a fact rather than a guess.
 *
 * On a 68k machine the native count will be zero, and that is the
 * correct answer rather than a missing feature. */
static int lsmod_patched_cfm(void) {
    long total = 0, patched = 0, nat = 0, old = 0, unk = 0;

    if (mac_trap_patch_scan(&total, &patched) != 0 ||
        mac_trap_patch_kinds(&nat, &old, &unk) != 0) {
        err("lsmod", "--patchedCFM",
            "the trap table cannot be read on this build");
        return 1;
    }

    outf("Of %ld patched traps (out of %ld):\n", patched, total);
    outf("  %6ld  PowerPC native   (reached through a routine descriptor)\n", nat);
    outf("  %6ld  68k code         (patched the original way)\n", old);
    if (unk)
        outf("  %6ld  unrecognised     (a descriptor this cannot read)\n", unk);
    out("");
    out("  A native patch holds a Mixed Mode routine descriptor rather");
    out("  than 68k instructions, which is how the emulator knows to");
    out("  hand control to the PowerPC side. On a 68k machine the native");
    out("  count is zero, which is the right answer and not a gap.");
    out("");
    out("  It still does not say WHOSE patch is whose: a descriptor");
    out("  records an instruction set, not an owner. And a PowerPC");
    out("  extension that never patches a trap -- one that works purely");
    out("  through CFM shared libraries -- does not appear here at all,");
    out("  because the Code Fragment Manager exposes no way to list");
    out("  what it has loaded.");
    return 0;
}

static int do_lsmod(int argc, char **argv) {
    long it = 0;
    ShModInfo m;
    int all = 0, i, n = 0, inactive = 0;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-a") || !strcmp(argv[i], "--all") ||
            !strcmp(argv[i], "inactive") || !strcmp(argv[i], "all"))
            all = 1;
        else if (!strcmp(argv[i], "--patched") || !strcmp(argv[i], "-p"))
            return lsmod_patched();
        else if (!strcmp(argv[i], "--patchedCFM") ||
                 !strcmp(argv[i], "--patchedcfm"))
            return lsmod_patched_cfm();
        else { err("lsmod", argv[i], "unknown option (try -a, --patched or --patchedCFM)"); return 1; }
    }

    out("TYPE  SIZE K  STATE     KIND            NAME");
    while (shmods_next(&it, &m, all)) {
        outf("%-4s %7ld  %-8s  %-14s  %s\n", m.type, m.sizeK,
             m.active ? "active" : "disabled",
             m.isControlPanel ? "control panel" : "extension", m.name);
        if (!m.active) inactive++;
        n++;
    }

    if (n == 0) {
        out("  (none reported -- system extensions exist only on");
        out("   Classic Mac OS, and this build reports none)");
        return 0;
    }
    if (!all)
        out("  (active only -- `lsmod -a` adds the disabled ones)");
    else if (inactive == 0)
        out("  (nothing is disabled)");
    return 0;
}

static int do_dump(int argc, char **argv) {
    unsigned char buf[256];
    char why[96];
    long pid = 0;
    unsigned long off = 0;
    int len = 128, got, i, j, isRom = 0;

    if (argc < 2) {
        err("dump", "",
            "usage: dump PID|rom [OFFSET [LENGTH]]  (read only)");
        return 1;
    }
    /* "rom" instead of a pid reads the System ROM. Worth having beside
     * the process dumps rather than as its own command: the question
     * "what is at this address" is the same question, and /proc/rom is
     * the same bytes. */
    if (!strcmp(argv[1], "rom")) isRom = 1;
    else {
        pid = atol(argv[1]);
        if (pid <= 0) { err("dump", argv[1], "not a pid or \"rom\""); return 1; }
    }

    if (argc > 2) {
        /* 0x... accepted, since an offset read off /proc/<pid>/maps is
         * written in hex there. */
        const char *p = argv[2];
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            off = 0; p += 2;
            while (*p) {
                int d;
                if (*p >= '0' && *p <= '9') d = *p - '0';
                else if (*p >= 'a' && *p <= 'f') d = *p - 'a' + 10;
                else if (*p >= 'A' && *p <= 'F') d = *p - 'A' + 10;
                else { err("dump", argv[2], "not a number"); return 1; }
                off = off * 16 + (unsigned long)d;
                p++;
            }
        } else off = (unsigned long)atol(argv[2]);
    }
    if (argc > 3) len = atoi(argv[3]);
    if (len <= 0) { err("dump", argv[3], "length must be positive"); return 1; }
    if (len > (int)sizeof(buf)) len = (int)sizeof(buf);

    why[0] = '\0';
    if (isRom) {
        got = mac_rom_read(off, buf, len);
        if (got < 0) { err("dump", "rom", "the ROM cannot be read on this build"); return 1; }
        if (got == 0) { err("dump", "rom", "past the end of the ROM"); return 1; }
    } else {
        got = shproc_read(pid, off, buf, len, why, (int)sizeof(why));
        if (got < 0) { err("dump", argv[1], why[0] ? why : "could not be read"); return 1; }
    }

    /* Sixteen bytes a line, hex then printable, which is the layout
     * everyone already knows how to read. */
    for (i = 0; i < got; i += 16) {
        char line[96];
        int n = 0;
        n += snprintf(line + n, sizeof(line) - (size_t)n, "%08lx ", off + (unsigned long)i);
        for (j = 0; j < 16; j++) {
            if (i + j < got)
                n += snprintf(line + n, sizeof(line) - (size_t)n, "%02x ", buf[i + j]);
            else
                n += snprintf(line + n, sizeof(line) - (size_t)n, "   ");
        }
        n += snprintf(line + n, sizeof(line) - (size_t)n, " ");
        for (j = 0; j < 16 && i + j < got; j++) {
            unsigned char c = buf[i + j];
            /* Printable Mac Roman only. A control byte drawn as itself
             * would move the cursor and ruin the column alignment the
             * dump exists for. */
            line[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';
        }
        line[n] = '\0';
        out(line);
    }
    if (got < len)
        outf("dump: %d bytes -- the %s ends here\n", got,
             isRom ? "ROM" : "partition");
    return 0;
}


/* ---- task switching -------------------------------------------------
 *
 * lsprogram lists what you can SWITCH TO, which is not the same set ps
 * reports: a background-only process has no user interface, so bringing
 * it to the front would do nothing visible. `ps` shows everything;
 * this shows what the switch is for.
 *
 * THE USEFUL ID is the small number in the first column. A pid here is
 * the low word of a Process Serial Number -- a seven-digit thing nobody
 * wants to retype -- so the listing numbers the programs 1, 2, 3 and
 * switchprogram takes that. It also takes a name, which is usually
 * easier still.
 *
 * The number is a POSITION IN THIS LISTING and shifts if a program
 * quits, which is exactly why the pid is still shown beside it and
 * still accepted.
 */
static int lsprogram_walk(int wantIndex, const char *wantName,
                           long *pidOut, int printing) {
    ShProcIter it = SHPROC_ITER_INIT;
    ShProcInfo p;
    int n = 0, found = 0;

    if (printing) out("  #  PID       NAME");
    while (shproc_next(&it, &p)) {
        if (p.isBackground) continue;         /* nothing to switch to */
        n++;
        if (printing)
            outf("%3d  %-9ld %s%s\n", n, p.pid, p.name, p.isSelf ? "  *" : "");
        if (found) continue;
        if (wantIndex > 0 && n == wantIndex) { *pidOut = p.pid; found = 1; }
        else if (wantName) {
            /* Case-insensitive PREFIX, so "simple" finds SimpleText.
             * HFS compares names without regard to case and so does
             * this, for the same reason: the user typed what they saw
             * on screen, not what the file system stored. */
            int i = 0;
            while (wantName[i] && p.name[i]) {
                char a = wantName[i], b = p.name[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
                if (a != b) break;
                i++;
            }
            if (!wantName[i]) { *pidOut = p.pid; found = 1; }
        }
    }
    if (printing && n == 0) out("  (no switchable programs reported)");
    if (printing) {
        out("");
        out("  switchprogram #|NAME|PID   -- `ps` lists background ones too");
    }
    return found ? n : 0;
}

static int do_lsprogram(int argc, char **argv) {
    long unused = 0;
    (void)argc; (void)argv;
    lsprogram_walk(0, 0, &unused, 1);
    return 0;
}

static int do_switchprogram(int argc, char **argv) {
    char why[96];
    long pid = 0;
    int isNum = 1, i;

    if (argc < 2) {
        err("switchprogram", "", "usage: switchprogram #|NAME|PID");
        return 1;
    }
    for (i = 0; argv[1][i]; i++)
        if (argv[1][i] < '0' || argv[1][i] > '9') { isNum = 0; break; }

    if (isNum) {
        long v = atol(argv[1]);
        /* Tried as a LISTING NUMBER first, then as a pid. A listing
         * number is a small count and a pid is seven digits, so the two
         * do not realistically collide -- but trying the friendlier one
         * first is what makes `switchprogram 2` mean what it looks
         * like. */
        if (!lsprogram_walk((int)v, 0, &pid, 0)) pid = v;
    } else if (!lsprogram_walk(0, argv[1], &pid, 0)) {
        err("switchprogram", argv[1],
            "no program of that name -- try `lsprogram`");
        return 1;
    }

    why[0] = '\0';
    if (shproc_activate(pid, why, (int)sizeof(why)) != 0) {
        err("switchprogram", argv[1], why[0] ? why : "could not switch");
        return 1;
    }
    return 0;
}

static int do_kill(int argc, char **argv) {
    char why[96];
    int i = 1, rc = 0, saidSignal = 0;

    if (argc < 2) { err("kill", "", "usage: kill [-SIG] PID..."); return 1; }

    if (argv[1][0] == '-') { i = 2; saidSignal = 1; }
    if (i >= argc) { err("kill", "", "usage: kill [-SIG] PID..."); return 1; }

    if (saidSignal)
        out("kill: signals do not exist here -- sending a quit request");

    for (; i < argc; i++) {
        long pid = atol(argv[i]);
        if (pid <= 0) { err("kill", argv[i], "not a pid"); rc = 1; continue; }
        why[0] = '\0';
        if (shproc_quit(pid, why, (int)sizeof(why)) != 0) {
            err("kill", argv[i], why[0] ? why : "could not be asked to quit");
            rc = 1;
        } else {
            /* Delivered is not gone, and saying "killed" would be
             * wrong: the application decides when, and may ask the user
             * first. */
            outf("kill: asked %ld to quit\n", pid);
        }
    }
    return rc;
}

static int do_echo(int argc, char **argv) {
    /* echo takes ONLY -n as an option, exactly as it does elsewhere.
     * Running it through the general option parser made
     * `echo "-- heading --"` vanish, because the parser saw a word
     * beginning with '-' and treated the whole thing as flags. */
    int first = 1, i, suppressNL = 0;
    if (argc > 1 && strcmp(argv[1], "-n") == 0) { suppressNL = 1; first = 2; }
    /* Word by word: a whole line of arguments can be longer than
     * any one buffer here. */
    for (i = first; i < argc; i++)
        outf(i > first ? " %s" : "%s", argv[i]);
    if (!suppressNL) outf("\n");
    return 0;
}

static int do_help(void) {
    out("Built-in commands:");
    out("  ls [-la1hAR] [--forked]   cd [DIR]    pwd");
    out("      sizes are data+resource, as the Finder counts;");
    out("      --forked lists the two forks separately");
    out("  cat [-n]         head/tail [-n N] wc [-lwc]");
    out("  cp [-r]          mv               rm [-rf]");
    out("  mkdir [-p]       rmdir            touch");
    out("  unbin [-f] F.bin MacBinary to a Mac file (forks, type, creator)");
    out("  macbin FILE      a Mac file to MacBinary FILE.bin, for sftp/scp");
    out("  binhex FILE      a Mac file to BinHex text FILE.hqx; unbinhex back");
    out("  unsit [-l] F.sit unpack a StuffIt archive (1.5 to 4.5)");
    out("  grep [-invlr]    find [-name P] [-type f|d]");
    out("  echo [-n]        ps [-l]          env      date");
    out("  pstree           processes by who launched what");
    out("  lsprogram        programs you can switch to, numbered");
    out("  switchprogram N  bring one to the front (also: fg)");
    out("  kill PID         ASKS an application to quit (no signals here)");
    out("  dump PID|rom [OFF [LEN]]  hex dump, READ ONLY");
    out("  /proc/rom        the System ROM as a readable file");
    out("  lsmod [-a]       system extensions; -a adds disabled ones");
    out("  lsmod --patched  which Toolbox traps no longer point at ROM");
    out("  lsmod --patchedCFM  of those, which are PowerPC native");
    out("  free             df               uptime   uname [-a]");
    out("  history          clear            help     exit");
    out("  color on|off     (directories blue, errors red, grep matches)");
    out("  rm [-rft] [--now]      -t/$RMTRASH=yes moves to the Trash");
    out("  alias [NAME[=VALUE]]   unalias NAME    make your own commands");
    out("  prompt [STYLE]   list or set the prompt; saved in macshellrc");
    out("  appearance vars (native frontend; menus set them, and they");
    out("  are saved in macshellrc):");
    out("    $FONT $FONTSIZE  the transcript font, e.g. Monaco / 9");
    out("    $SCREEN          black-on-white or white-on-black");
    out("    $WINDOW          size as WIDTHxHEIGHT, reduced to fit");
    out("  $PS1             the prompt: \\w \\W \\u \\h \\$ \\n \\e");
    out("                   e.g. export PS1=\"\\e[37m\\e[40m\\w\\e[0m $ \"");
    out("  set  export  unset      NAME=value   $NAME   ${NAME:-default}");
    out("  test / [ ]       sh FILE   . FILE   ./FILE   shift");
    out("  scripts: if/elif/else/fi  while/until/do/done  for X in ..");
    out("           case/in/esac  break  continue  read [-p]  :  true  false");
    out("           cmd1 && cmd2   cmd1 || cmd2   cmd1 ; cmd2");
    out("  fastfetch        system summary (also: ff, neofetch)");
    out("  man [PAGE]       manual: try 'man scripting' or 'man sh'");
    out("  fsdebug [PATH]   how a path resolves (volume, directory ID)");
    out("  macshellrc       startup script beside the app; written on");
    out("                   first run. Sets $PATH (entries split by ';').");
    out("  $SEARCHALL=ALL   look beyond $PATH for applications;");
    out("                   anything else (the default) means $PATH only.");
    out("");
    out("  Applications (started, not run inside the shell):");
    out("    nano [FILE]              the editor built with this project");
    out("    simpletext [FILE]        SimpleText / TeachText");
    out("    open FILE                whatever application owns the file");
    out("    NAME [FILE]              an application in this folder, by name");
    out("");
    out("  text: sed sort uniq cut tr nl rev tac tee fold paste comm");
    out("        basename dirname seq   (they read FILES; there are no pipes)");
    out("");
    out("Redirection: > >> <    Globs: * ?    Quotes: ' \"");
    out("/proc is synthesised, one directory per running application:");
    out("  cat /proc/meminfo        cat /proc/<pid>/status");
    out("  cat /proc/<pid>/maps     where its partition sits in memory");
    out("  /proc/<pid>/mem          its memory, READ ONLY and binary --");
    out("                           `dump PID` is the readable view");
    return 0;
}

static int do_history(void) {
    int i, n = sh_history_count();
    for (i = 0; i < n; i++) outf("%5d  %s\n", i + 1, sh_history_get(i));
    return 0;
}

static int do_free(void) {
    ShMemStat m;
    procfs_memstat(&m);
    out("              total        free     largest");
    /* System: memory outside every partition, as About This Computer
     * shows it. Missing on a system without temporary memory. */
    if (m.sysFreeK >= 0)
        outf("System:%11ld %11ld %11ld\n", m.totalK, m.sysFreeK, m.sysLargestK);
    else
        outf("System:%11ld %11s %11s\n", m.totalK, "-", "-");
    /* This shell's partition. Free counts heap room not yet expanded
     * into, which FreeMem() alone leaves out. */
    outf("App:   %11ld %11ld %11ld\n", m.partK, m.appFreeK, m.appLargestK);
    /* The shell's own working pool, which is what scripts and sort
     * actually draw on. */
    outf("Pool:  %11d %11d %11d   (peak %d)\n",
         shpool_size(), shpool_size() - shpool_used(),
         shpool_size() - shpool_used(), shpool_peak());
    return 0;
}

static int do_uptime(void) {
    char buf[128];
    unsigned long secs = 0;
    if (procfs_read("/proc/uptime", buf, (int)sizeof(buf)) < 0) return 1;
    secs = strtoul(buf, NULL, 10);
    outf("up %lu:%02lu:%02lu\n", secs / 3600, (secs / 60) % 60, secs % 60);
    return 0;
}

static int do_uname(int argc, char **argv) {
    char flags[8], ver[64];
    getopts(argc, argv, "asnrmv", flags);
    if (procfs_read("/proc/version", ver, (int)sizeof(ver)) < 0) strcpy(ver, "unknown\n");
    {
        char *nl = strchr(ver, '\n'); if (nl) *nl = '\0';
    }
    if (has(flags,'a')) outf("MacOS macsh %s\n", ver);
    else out("MacOS");
    return 0;
}

/* df: every mounted volume, or the ones holding the paths given.
 * -h gives K/M/G instead of 1K blocks. */
static void df_size(char *buf, unsigned long long b, int human) {
    if (!human) { sprintf(buf, "%lu", (unsigned long)(b / 1024)); return; }
    if (b >= 1024ULL * 1024 * 1024)
        sprintf(buf, "%lu.%luG", (unsigned long)(b >> 30),
                (unsigned long)((b % (1ULL << 30)) * 10 >> 30));
    else if (b >= 1024UL * 1024)
        sprintf(buf, "%luM", (unsigned long)(b >> 20));
    else
        sprintf(buf, "%luK", (unsigned long)(b >> 10));
}

static int do_df(int argc, char **argv, char *flags) {
    int first = getopts(argc, argv, "hk", flags);
    int human = has(flags, 'h'), i, v, rc = 0;
    char path[300], t[24], u[24], a[24];
    unsigned long long total, avail;
    outf("%-24s %10s %10s %10s %4s\n", "Volume",
         human ? "Size" : "1K-blocks", "Used", "Available", "Use%");
    for (v = 1; shfs_volume(v, path, sizeof(path), &total, &avail) == 0; v++) {
        unsigned long pct;
        size_t pl = strlen(path);
        if (first < argc) {                 /* only volumes holding these */
            int want = 0;
            for (i = first; i < argc; i++) {
                sh_resolve(argv[i], gPathA, sizeof(gPathA));
                if (!strncmp(gPathA, path, pl) &&
                    (gPathA[pl] == '/' || gPathA[pl] == '\0' || pl == 1))
                    want = 1;
            }
            if (!want) continue;
        }
        pct = total ? (unsigned long)((total - avail) * 100 / total) : 0;
        df_size(t, total, human);
        df_size(u, total - avail, human);
        df_size(a, avail, human);
        outf("%-24s %10s %10s %10s %3lu%%\n", path, t, u, a, pct);
    }
    if (v == 1) { err("df", "", "no volumes"); rc = 1; }
    return rc;
}

/* env lists the EXPORTED variables plus the ones the shell maintains
 * itself, which is what a POSIX env does. `set` lists everything. */
static int do_env(void) {
    int i, n;
    outf("PWD=%s\n", sh_cwd());
    out("SHELL=/bin/macsh");
    out("HOME=/");
    var_sort();
    n = var_count();
    for (i = 0; i < n; i++) {
        const char *k, *v; int exp = 0;
        if (var_at(i, &k, &v, &exp) && exp) outf("%s=%s\n", k, v);
    }
    return 0;
}

static int do_set(void) {
    int i, n;
    var_sort();
    n = var_count();
    for (i = 0; i < n; i++) {
        const char *k, *v;
        if (var_at(i, &k, &v, NULL)) outf("%s=%s\n", k, v);
    }
    return 0;
}

static int do_export(int argc, char **argv) {
    int i, rc = 0;
    if (argc < 2) {          /* export with no operands lists, as sh does */
        int n = var_count();
        var_sort();
        for (i = 0; i < n; i++) {
            const char *k, *v; int exp = 0;
            if (var_at(i, &k, &v, &exp) && exp) outf("export %s=%s\n", k, v);
        }
        return 0;
    }
    for (i = 1; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (eq) {
            *eq = '\0';
            if (var_set(argv[i], eq + 1) != 0 || var_export(argv[i]) != 0) {
                err("export", argv[i], "not a valid name"); rc = 1;
            }
            *eq = '=';
        } else if (var_export(argv[i]) != 0) {
            err("export", argv[i], "not a valid name"); rc = 1;
        }
    }
    return rc;
}

static int do_unset(int argc, char **argv) {
    int i;
    for (i = 1; i < argc; i++) var_unset(argv[i]);
    return 0;
}

/* ---- test / [ ------------------------------------------------------ */

/* POSIX test(1), the operators that matter without a process table.
 * `[` requires a closing `]`, which is checked rather than ignored. */
static int do_test(int argc, char **argv) {
    int n = argc, negate = 0, i = 1;
    ShDirEnt st;

    if (strcmp(argv[0], "[") == 0) {
        if (n < 2 || strcmp(argv[n - 1], "]") != 0) {
            err("[", "", "missing ]");
            return 2;
        }
        n--;                                  /* drop the ] */
    }
    if (i < n && strcmp(argv[i], "!") == 0) { negate = 1; i++; }

    {
        int result = 0;                       /* shell truth: 0 = true */

        if (i >= n) result = 1;                            /* test      */
        else if (n - i == 1) result = argv[i][0] ? 0 : 1;  /* test STR  */
        else if (n - i == 2) {                             /* test -X A */
            const char *op = argv[i], *a = argv[i + 1];
            char path[SH_PATH_MAX + 1];
            sh_resolve(a, path, sizeof(path));
            if      (!strcmp(op, "-z")) result = a[0] ? 1 : 0;
            else if (!strcmp(op, "-n")) result = a[0] ? 0 : 1;
            else if (!strcmp(op, "-e")) result = (shfs_stat(path, &st) == 0) ? 0 : 1;
            else if (!strcmp(op, "-f")) result = (shfs_stat(path, &st) == 0 && !st.isDir) ? 0 : 1;
            else if (!strcmp(op, "-d")) result = (shfs_stat(path, &st) == 0 && st.isDir) ? 0 : 1;
            /* -s is "exists and is not empty". An application has an
             * empty DATA fork and all its content in the resource
             * fork, so the data fork alone would call it empty. */
            else if (!strcmp(op, "-s")) result = (shfs_stat(path, &st) == 0 &&
                                                  (st.size + st.rsize) > 0) ? 0 : 1;
            else if (!strcmp(op, "-r") || !strcmp(op, "-w"))
                /* HFS has no permission bits this shell honours, so
                 * readable/writable reduce to "exists" rather than
                 * pretending to check something. */
                result = (shfs_stat(path, &st) == 0) ? 0 : 1;
            else { err("test", op, "unknown operator"); return 2; }
        }
        else if (n - i == 3) {                             /* test A op B */
            const char *a = argv[i], *op = argv[i + 1], *b = argv[i + 2];
            if      (!strcmp(op, "="))   result = strcmp(a, b) == 0 ? 0 : 1;
            else if (!strcmp(op, "!="))  result = strcmp(a, b) != 0 ? 0 : 1;
            else if (!strcmp(op, "-eq")) result = atol(a) == atol(b) ? 0 : 1;
            else if (!strcmp(op, "-ne")) result = atol(a) != atol(b) ? 0 : 1;
            else if (!strcmp(op, "-lt")) result = atol(a) <  atol(b) ? 0 : 1;
            else if (!strcmp(op, "-le")) result = atol(a) <= atol(b) ? 0 : 1;
            else if (!strcmp(op, "-gt")) result = atol(a) >  atol(b) ? 0 : 1;
            else if (!strcmp(op, "-ge")) result = atol(a) >= atol(b) ? 0 : 1;
            else { err("test", op, "unknown operator"); return 2; }
        }
        else { err("test", "", "too many arguments"); return 2; }

        return negate ? !result : result;
    }
}

/* ---- read ----------------------------------------------------------- */

/* read [-r] [-p PROMPT] NAME...
 *
 * Splits the input line across the named variables on blanks, with the
 * LAST name receiving everything that remains -- the POSIX rule, and
 * the reason `read first rest` behaves as people expect. With no names
 * the line goes to REPLY, as in bash. */
static int do_read(int argc, char **argv) {
    char flags[8];
    int first = getopts(argc, argv, "r", flags);
    char line[SH_MAX_LINE + 1];
    int i;

    /* -p PROMPT is a bash extension worth having: without a prompt a
     * script that reads looks like it has hung. */
    for (i = 1; i < argc - 1; i++) {
        if (strcmp(argv[i], "-p") == 0) {
            outf("%s", argv[i + 1]);
            if (first <= i + 1) first = i + 2;
        }
    }

    if (!sh_read_line(line, sizeof(line))) {
        return 1;                       /* end of input: read fails */
    }

    if (first >= argc) { var_set("REPLY", line); return 0; }

    {
        char *p = line;
        for (i = first; i < argc; i++) {
            char *start;
            while (*p == ' ' || *p == '\t') p++;
            start = p;
            if (i == argc - 1) {
                /* last variable takes the rest of the line */
                var_set(argv[i], start);
                break;
            }
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = '\0';
            var_set(argv[i], start);
        }
    }
    return 0;
}

/* ---- dispatch ------------------------------------------------------ */

int cmd_dispatch(int argc, char **argv,
                 const char *outFile, int append, const char *inFile) {
    static char flagbuf[16];
    int rc;

    (void)inFile;    /* no command reads stdin: there is no stdin here */

    gRedir = NULL;
    if (outFile) {
        char path[SH_PATH_MAX + 1];
        sh_resolve(outFile, path, sizeof(path));
        gRedir = shfs_fopen(path, append ? "ab" : "wb");
        if (!gRedir) { err("sh", outFile, "Cannot open for writing"); return 1; }
    }

    if      (!strcmp(argv[0], "ls"))      rc = do_ls(argc, argv, flagbuf);
    else if (!strcmp(argv[0], "cd"))      rc = do_cd(argc, argv);
    else if (!strcmp(argv[0], "pwd"))     { out(sh_cwd()); rc = 0; }
    else if (!strcmp(argv[0], "cat"))     rc = do_cat(argc, argv);
    else if (!strcmp(argv[0], "head"))    rc = do_headtail(argc, argv, 1);
    else if (!strcmp(argv[0], "tail"))    rc = do_headtail(argc, argv, 0);
    else if (!strcmp(argv[0], "wc"))      rc = do_wc(argc, argv);
    else if (!strcmp(argv[0], "cp"))      rc = do_cp(argc, argv);
    else if (!strcmp(argv[0], "mv"))      rc = do_mv(argc, argv);
    else if (!strcmp(argv[0], "rm"))      rc = do_rm(argc, argv);
    else if (!strcmp(argv[0], "mkdir"))   rc = do_mkdir(argc, argv);
    else if (!strcmp(argv[0], "rmdir"))   rc = do_rmdir(argc, argv);
    else if (!strcmp(argv[0], "touch"))   rc = do_touch(argc, argv);
    else if (!strcmp(argv[0], "lock"))    rc = do_lock(argc, argv, 1);
    else if (!strcmp(argv[0], "unlock"))  rc = do_lock(argc, argv, 0);
    else if (!strcmp(argv[0], "unbin"))   rc = do_unbin(argc, argv);
    else if (!strcmp(argv[0], "macbin"))  rc = do_macbin(argc, argv);
    else if (!strcmp(argv[0], "binhex"))  rc = do_binhex(argc, argv);
    else if (!strcmp(argv[0], "unbinhex"))rc = do_unbinhex(argc, argv);
    else if (!strcmp(argv[0], "unsit"))   rc = do_unsit(argc, argv);
    else if (!strcmp(argv[0], "grep"))    rc = do_grep(argc, argv);
    else if (!strcmp(argv[0], "find"))    rc = do_find(argc, argv);
    else if (!strcmp(argv[0], "echo"))    rc = do_echo(argc, argv);
    else if (!strcmp(argv[0], "nano"))    rc = do_nano(argc, argv);
    else if (!strcmp(argv[0], "simpletext") ||
             !strcmp(argv[0], "teachtext")) rc = do_simpletext(argc, argv);
    else if (!strcmp(argv[0], "open"))    rc = do_open(argc, argv);
    else if (!strcmp(argv[0], "prompt"))  rc = do_prompt(argc, argv);
    else if (!strcmp(argv[0], "alias"))   rc = do_alias(argc, argv);
    else if (!strcmp(argv[0], "unalias")) rc = do_unalias(argc, argv);
    else if (!strcmp(argv[0], "ps"))      rc = do_ps(argc, argv);
    else if (!strcmp(argv[0], "pstree"))  rc = do_pstree();
    /* Singular, to match switchprogram. The plural is still
     * accepted and deliberately not documented: it was the name
     * for a while and a habit should not produce "command not
     * found". */
    else if (!strcmp(argv[0], "lsprogram") ||
             !strcmp(argv[0], "lsprograms")) rc = do_lsprogram(argc, argv);
    else if (!strcmp(argv[0], "switchprogram") ||
             !strcmp(argv[0], "fg"))     rc = do_switchprogram(argc, argv);
    else if (!strcmp(argv[0], "kill"))    rc = do_kill(argc, argv);
    else if (!strcmp(argv[0], "dump"))    rc = do_dump(argc, argv);
    else if (!strcmp(argv[0], "lsmod"))   rc = do_lsmod(argc, argv);
    else if (!strcmp(argv[0], "env"))     rc = do_env();
    else if (!strcmp(argv[0], "set"))     rc = do_set();
    else if (!strcmp(argv[0], "export"))  rc = do_export(argc, argv);
    else if (!strcmp(argv[0], "unset"))   rc = do_unset(argc, argv);
    else if (!strcmp(argv[0], "test") || !strcmp(argv[0], "["))
                                          rc = do_test(argc, argv);
    else if (!strcmp(argv[0], "shift"))   { script_shift(argc > 1 ? atoi(argv[1]) : 1); rc = 0; }
    else if (!strcmp(argv[0], "read"))    rc = do_read(argc, argv);
    else if (!strcmp(argv[0], "sed"))     rc = tu_sed(argc, argv);
    else if (!strcmp(argv[0], "sort"))    rc = tu_sort(argc, argv);
    else if (!strcmp(argv[0], "uniq"))    rc = tu_uniq(argc, argv);
    else if (!strcmp(argv[0], "cut"))     rc = tu_cut(argc, argv);
    else if (!strcmp(argv[0], "tr"))      rc = tu_tr(argc, argv);
    else if (!strcmp(argv[0], "nl"))      rc = tu_nl(argc, argv);
    else if (!strcmp(argv[0], "rev"))     rc = tu_rev(argc, argv);
    else if (!strcmp(argv[0], "tac"))     rc = tu_tac(argc, argv);
    else if (!strcmp(argv[0], "tee"))     rc = tu_tee(argc, argv);
    else if (!strcmp(argv[0], "fold"))    rc = tu_fold(argc, argv);
    else if (!strcmp(argv[0], "paste"))   rc = tu_paste(argc, argv);
    else if (!strcmp(argv[0], "comm"))    rc = tu_comm(argc, argv);
    else if (!strcmp(argv[0], "basename"))rc = tu_basename(argc, argv);
    else if (!strcmp(argv[0], "dirname")) rc = tu_dirname(argc, argv);
    else if (!strcmp(argv[0], "seq"))     rc = tu_seq(argc, argv);
    else if (!strcmp(argv[0], ":"))       rc = 0;      /* the null command */
    else if (!strcmp(argv[0], "true"))    rc = 0;
    else if (!strcmp(argv[0], "false"))   rc = 1;
    else if (!strcmp(argv[0], "break"))   { sh_set_break(argc > 1 ? atoi(argv[1]) : 1); rc = 0; }
    else if (!strcmp(argv[0], "continue")){ sh_set_continue(argc > 1 ? atoi(argv[1]) : 1); rc = 0; }
    else if (!strcmp(argv[0], "return"))  { sh_set_return(argc > 1 ? atoi(argv[1]) : 0); rc = 0; }
    else if (!strcmp(argv[0], "sh") || !strcmp(argv[0], "bash")) {
        if (argc < 2) { err("sh", "", "no script given"); rc = 2; }
        else rc = script_run(argv[1], argc - 1, argv + 1, 0);
    }
    else if (!strcmp(argv[0], ".") || !strcmp(argv[0], "source")) {
        /* Runs in the CURRENT shell, so variables it sets persist and
         * its positional parameters are left alone -- the difference
         * between `. file` and `sh file`. */
        if (argc < 2) { err(".", "", "no script given"); rc = 2; }
        else rc = script_run(argv[1], argc - 1, argv + 1, 1);
    }
    else if (!strcmp(argv[0], "free"))    rc = do_free();
    else if (!strcmp(argv[0], "uptime"))  rc = do_uptime();
    else if (!strcmp(argv[0], "uname"))   rc = do_uname(argc, argv);
    else if (!strcmp(argv[0], "df"))      rc = do_df(argc, argv, flagbuf);
    else if (!strcmp(argv[0], "history")) rc = do_history();
    else if (!strcmp(argv[0], "color") || !strcmp(argv[0], "colour")) {
        if (argc > 1 && (!strcmp(argv[1], "off") || !strcmp(argv[1], "never")))
            shc_set_enabled(0);
        else if (argc > 1 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "always")))
            shc_set_enabled(1);
        outf("color is %s\n", shc_enabled() ? "on" : "off");
        rc = 0;
    }
    else if (!strcmp(argv[0], "fastfetch") || !strcmp(argv[0], "neofetch") ||
             !strcmp(argv[0], "ff"))      rc = cmd_fastfetch(argc, argv);
    else if (!strcmp(argv[0], "fsdebug")) {
        /* Reports how the filesystem layer resolved a path. Included
         * deliberately: when a listing shows the wrong disk, the
         * symptom is the same whatever the cause, and this turns a
         * description into facts. */
        char buf[512], path[SH_PATH_MAX + 1];
        sh_resolve(argc > 1 ? argv[1] : ".", path, sizeof(path));
        shfs_describe(path, buf, sizeof(buf));
        out(buf);
        rc = 0;
    }
    else if (!strcmp(argv[0], "man"))     rc = cmd_man(argc, argv);
    else if (!strcmp(argv[0], "help"))    rc = do_help();
    else if (!strcmp(argv[0], "clear")) {
        /* Ask the frontend. Printing a form feed only ever drew an
         * unrecognised glyph -- there is no terminal to interpret it. */
        if (!sh_clear_screen())
            sh_out("clear: this frontend cannot clear its display");
        rc = 0;
    }
    else {
        /* Before giving up: if the word names an existing file, run it
         * as a script. That covers ./build.sh and a bare name alike,
         * which is what a user expects even though there is no exec
         * bit on HFS to consult. */
        char path[SH_PATH_MAX + 1];
        char why[96];
        ShDirEnt st;
        /* A shell function shadows an external script, which is the
         * POSIX lookup order. */
        int frc = script_call_function(argv[0], argc, argv);
        if (frc < 0 && sh_extra_command)
            frc = sh_extra_command(argc, argv);
        if (frc >= 0) { rc = frc; }
        else {
        sh_resolve(argv[0], path, sizeof(path));
        if (shfs_stat(path, &st) == 0 && !st.isDir) {
            /* A file by that name in the current folder. If the Finder
             * says it is an application, START it -- typing the name
             * of a program you can see in the folder should run it,
             * and any filename after it is the document to open.
             * Otherwise it is a script, as before. */
            if (shl_is_app(path)) rc = run_local_app(path, argc, argv);
            else                  rc = script_run(argv[0], argc, argv, 0);
        } else if (shl_launch(argv[0],
                              argc > 1 ? (sh_resolve(argv[1], path,
                                                     sizeof(path)), path) : 0,
                              why, (int)sizeof(why)) == 0) {
            /* Not here, but an application of that name turned up in
             * one of the usual folders. Searching before giving up is
             * the difference between "SimpleText" working from
             * anywhere and only working in the one folder it lives
             * in. */
            rc = 0;
        } else {
            sh_outf("%s: command not found\n", argv[0]);
            rc = 127;                 /* the status a shell uses for this */
        }
        }
    }

    if (gRedir) { fclose(gRedir); gRedir = NULL; }
    return rc;
}

/* Commands a program adds on top of the built-in ones (the SSH server's
 * "sshd", say). Returns -1 for a name it does not know. */
int (*sh_extra_command)(int argc, char **argv);
int (*sh_stop_check)(void);
int sh_should_stop(void) { return sh_stop_check ? sh_stop_check() : 0; }
