/*
 * textutils.c -- the standard tools for manipulating file contents as
 * text: sed, sort, uniq, cut, tr, nl, rev, tac, tee, paste, fold,
 * comm, basename, dirname, seq.
 *
 * WHY THEY TAKE FILES RATHER THAN A PIPE
 * There is no fork() on Classic Mac OS, so there is no second process
 * to pipe into. Each tool therefore reads named files and writes
 * through the shell's redirection, which is how you compose them:
 *
 *     sort names.txt > sorted.txt
 *     uniq -c sorted.txt > counts.txt
 *
 * That is the one ergonomic difference from a Unix shell. Everything
 * else -- option letters, operand order, exit status -- follows.
 *
 * MEMORY: the streaming tools (sed, tr, nl, rev, tee, fold, cut) hold
 * exactly one line. The tools that cannot stream by nature -- sort,
 * tac, and uniq's grouping -- use a bounded line table and say so when
 * a file is too big, rather than truncating silently.
 */

#include "commands.h"
#include "shell.h"
#include "shellfs.h"
#include "shregex.h"
#include "shpool.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#define TU_LINE   256
#define TU_LINES  400            /* sort/tac capacity */

/* Line TEXT comes from the shared pool and is released the moment the
 * tool finishes. The old dedicated 16 KB buffer sat reserved for the
 * whole session so that one sort of a large file would fit -- and a
 * sort run from inside a script had to coexist with the script's own
 * 8 KB buffer anyway. Drawing both from one stack pool means the
 * memory is available to whichever actually needs it, and a sort can
 * now use more than 16 KB if nothing else is holding the pool. */
static char *gLineP[TU_LINES];
static int   gNLines;
static int   gPoolMark;

/* Emits through the same path as the rest of the shell, so redirection
 * and colour behave identically. */
extern void tu_out(const char *s);
extern void tu_outf(const char *fmt, ...);

/* ---- shared helpers ------------------------------------------------ */

static FILE *open_arg(const char *cmd, const char *name) {
    char path[SH_PATH_MAX + 1];
    FILE *fp;
    sh_resolve(name, path, sizeof(path));
    fp = shfs_fopen(path, "r");
    if (!fp) tu_outf("%s: %s: No such file or directory\n", cmd, name);
    return fp;
}

static void chomp(char *s) {
    size_t n = strlen(s);
    while (n && (s[n-1] == '\n' || s[n-1] == '\r')) s[--n] = '\0';
}

/* Loads a file into the bounded line table. Returns -1 if it does not
 * fit, having said so: silently dropping the tail of a sort would be
 * far worse than refusing. */
static int load_lines(const char *cmd, const char *name) {
    FILE *fp = open_arg(cmd, name);
    char buf[TU_LINE];

    gNLines = 0;
    gPoolMark = shpool_mark();
    if (!fp) return -1;
    while (shfs_fgets(buf, sizeof(buf), fp)) {
        int n;
        char *dst;
        chomp(buf);
        n = (int)strlen(buf) + 1;
        if (gNLines >= TU_LINES) {
            fclose(fp);
            shpool_release(gPoolMark);
            tu_outf("%s: %s: too many lines (limit %d)\n", cmd, name, TU_LINES);
            return -1;
        }
        dst = shpool_alloc(n);
        if (!dst) {
            fclose(fp);
            shpool_release(gPoolMark);
            tu_outf("%s: %s: file too large for available memory\n", cmd, name);
            return -1;
        }
        memcpy(dst, buf, (size_t)n);
        gLineP[gNLines++] = dst;
    }
    fclose(fp);
    return 0;
}

/* Every caller of load_lines() must pair this, or the pool leaks for
 * the rest of the session. */
static void free_lines(void) { shpool_release(gPoolMark); gNLines = 0; }

/* ---- sed ----------------------------------------------------------- */

/* Applies s/RE/REPL/[g] to one line, in place. `&` in the replacement
 * stands for the matched text, as in sed. */
static void sed_subst(char *line, const char *re, const char *rep, int global) {
    char out[TU_LINE * 2];
    int pos = 0, w = 0;

    for (;;) {
        int start, len, i;
        if (!shre_find(re, line + pos, &start, &len)) break;
        for (i = 0; i < start && w < (int)sizeof(out) - 1; i++)
            out[w++] = line[pos + i];
        for (i = 0; rep[i] && w < (int)sizeof(out) - 1; i++) {
            if (rep[i] == '\\' && rep[i+1]) { out[w++] = rep[++i]; continue; }
            if (rep[i] == '&') {                 /* the matched text */
                int k;
                for (k = 0; k < len && w < (int)sizeof(out) - 1; k++)
                    out[w++] = line[pos + start + k];
                continue;
            }
            out[w++] = rep[i];
        }
        pos += start + len;
        if (len == 0) {                          /* empty match: advance */
            if (!line[pos]) break;
            if (w < (int)sizeof(out) - 1) out[w++] = line[pos++];
        }
        if (!global) break;
    }
    while (line[pos] && w < (int)sizeof(out) - 1) out[w++] = line[pos++];
    out[w] = '\0';
    strncpy(line, out, TU_LINE - 1);
    line[TU_LINE - 1] = '\0';
}

/* sed [-n] SCRIPT FILE...
 * Scripts supported: s/RE/REPL/[g], d, p, and NUMq. */
int tu_sed(int argc, char **argv) {
    int quiet = 0, first = 1, i;
    const char *script;

    if (argc > 1 && strcmp(argv[1], "-n") == 0) { quiet = 1; first = 2; }
    if (first >= argc) { tu_out("usage: sed [-n] SCRIPT FILE..."); return 2; }
    script = argv[first++];
    if (first >= argc) { tu_out("sed: no input file"); return 2; }

    for (i = first; i < argc; i++) {
        FILE *fp = open_arg("sed", argv[i]);
        char line[TU_LINE];
        long lineNo = 0;
        if (!fp) return 1;
        while (shfs_fgets(line, sizeof(line), fp)) {
            int deleted = 0, printIt = !quiet;
            chomp(line);
            lineNo++;

            if (script[0] == 's' && script[1]) {
                char re[TU_LINE], rep[TU_LINE];
                char delim = script[1];
                const char *p = script + 2;
                int n = 0, global = 0;
                while (*p && *p != delim && n < TU_LINE - 1) {
                    if (*p == '\\' && p[1] == delim) { re[n++] = delim; p += 2; continue; }
                    re[n++] = *p++;
                }
                re[n] = '\0';
                if (*p == delim) p++;
                n = 0;
                while (*p && *p != delim && n < TU_LINE - 1) {
                    if (*p == '\\' && p[1] == delim) { rep[n++] = delim; p += 2; continue; }
                    rep[n++] = *p++;
                }
                rep[n] = '\0';
                if (*p == delim) p++;
                while (*p) { if (*p == 'g') global = 1; p++; }
                sed_subst(line, re, rep, global);
            } else if (strcmp(script, "d") == 0) {
                deleted = 1;
            } else if (strcmp(script, "p") == 0) {
                printIt = 1;
                if (!quiet) tu_out(line);        /* p without -n doubles */
            }

            if (!deleted && printIt) tu_out(line);
        }
        fclose(fp);
    }
    return 0;
}

/* ---- sort ----------------------------------------------------------- */

static int gSortNum, gSortFold, gSortRev;

static int sort_cmp(const char *a, const char *b) {
    int r;
    if (gSortNum) {
        long x = atol(a), y = atol(b);
        r = (x < y) ? -1 : (x > y ? 1 : 0);
    } else if (gSortFold) {
        const char *p = a, *q = b;
        for (;;) {
            char c = *p, d = *q;
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (d >= 'A' && d <= 'Z') d = (char)(d - 'A' + 'a');
            if (c != d) { r = (c < d) ? -1 : 1; break; }
            if (!c) { r = 0; break; }
            p++; q++;
        }
    } else {
        r = strcmp(a, b);
    }
    return gSortRev ? -r : r;
}

int tu_sort(int argc, char **argv) {
    char flags[8];
    int first = getopts_pub(argc, argv, "rnufd", flags);
    int i, j, uniqueOnly = strchr(flags, 'u') != NULL;

    gSortNum  = strchr(flags, 'n') != NULL;
    gSortFold = strchr(flags, 'f') != NULL;
    gSortRev  = strchr(flags, 'r') != NULL;

    if (first >= argc) { tu_out("usage: sort [-rnuf] FILE"); return 2; }
    if (load_lines("sort", argv[first]) != 0) return 1;

    /* Insertion sort: the table is bounded at a few hundred lines, and
     * a quicksort's recursion is not worth the stack here. */
    for (i = 1; i < gNLines; i++) {
        char *key = gLineP[i];
        j = i - 1;
        while (j >= 0 && sort_cmp(gLineP[j], key) > 0) { gLineP[j+1] = gLineP[j]; j--; }
        gLineP[j+1] = key;
    }
    for (i = 0; i < gNLines; i++) {
        if (uniqueOnly && i > 0 && sort_cmp(gLineP[i-1], gLineP[i]) == 0) continue;
        tu_out(gLineP[i]);
    }
    free_lines();
    return 0;
}

/* ---- uniq ------------------------------------------------------------ */

int tu_uniq(int argc, char **argv) {
    char flags[8];
    int first = getopts_pub(argc, argv, "cdu", flags);
    FILE *fp;
    char cur[TU_LINE], prev[TU_LINE];
    long count = 0;
    int havePrev = 0;
    int wantCount = strchr(flags, 'c') != NULL;
    int onlyDup   = strchr(flags, 'd') != NULL;
    int onlyUniq  = strchr(flags, 'u') != NULL;

    if (first >= argc) { tu_out("usage: uniq [-cdu] FILE"); return 2; }
    fp = open_arg("uniq", argv[first]);
    if (!fp) return 1;

    prev[0] = '\0';
    while (shfs_fgets(cur, sizeof(cur), fp)) {
        chomp(cur);
        if (havePrev && strcmp(cur, prev) == 0) { count++; continue; }
        if (havePrev) {
            if ((!onlyDup && !onlyUniq) || (onlyDup && count > 1) || (onlyUniq && count == 1)) {
                if (wantCount) tu_outf("%7ld %s\n", count, prev);
                else tu_out(prev);
            }
        }
        strcpy(prev, cur);
        havePrev = 1;
        count = 1;
    }
    if (havePrev) {
        if ((!onlyDup && !onlyUniq) || (onlyDup && count > 1) || (onlyUniq && count == 1)) {
            if (wantCount) tu_outf("%7ld %s\n", count, prev);
            else tu_out(prev);
        }
    }
    fclose(fp);
    return 0;
}

/* ---- cut -------------------------------------------------------------- */

/* cut -f LIST [-d CHAR] FILE   or   cut -c LIST FILE */
int tu_cut(int argc, char **argv) {
    char delim = '\t';
    const char *list = NULL;
    int byChar = 0, i, first = 1;
    FILE *fp;
    char line[TU_LINE];

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) { delim = argv[++i][0]; first = i + 1; }
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) { list = argv[++i]; first = i + 1; }
        else if (!strcmp(argv[i], "-c") && i + 1 < argc) { list = argv[++i]; byChar = 1; first = i + 1; }
        else if (argv[i][0] != '-') { first = i; break; }
    }
    if (!list || first >= argc) { tu_out("usage: cut -f LIST [-d C] FILE | cut -c LIST FILE"); return 2; }

    fp = open_arg("cut", argv[first]);
    if (!fp) return 1;

    while (shfs_fgets(line, sizeof(line), fp)) {
        char out[TU_LINE];
        int w = 0;
        chomp(line);
        {
            const char *L = list;
            int emitted = 0;
            while (*L) {
                long a, b;
                char *end;
                a = strtol(L, &end, 10);
                if (end == L) break;
                L = end;
                b = a;
                if (*L == '-') { L++; b = strtol(L, &end, 10); if (end == L) b = 100000; L = end; }
                if (*L == ',') L++;
                if (byChar) {
                    int k;
                    for (k = (int)a; k <= (int)b && k <= (int)strlen(line); k++)
                        if (w < TU_LINE - 1) out[w++] = line[k-1];
                } else {
                    /* walk to field a..b */
                    int f = 1;
                    const char *p = line, *fs = line;
                    while (f <= (int)b && *fs) {
                        p = fs;
                        while (*p && *p != delim) p++;
                        if (f >= (int)a) {
                            if (emitted && w < TU_LINE - 1) out[w++] = delim;
                            while (fs < p && w < TU_LINE - 1) out[w++] = *fs++;
                            emitted = 1;
                        }
                        fs = *p ? p + 1 : p;
                        f++;
                    }
                }
            }
        }
        out[w] = '\0';
        tu_out(out);
    }
    fclose(fp);
    return 0;
}

/* ---- tr ---------------------------------------------------------------- */

/* Expands "a-z" ranges into an explicit set. */
static void tr_expand(const char *in, char *out, int cap) {
    int w = 0;
    while (*in && w < cap - 1) {
        if (in[1] == '-' && in[2] && in[2] != '\0') {
            char c;
            for (c = in[0]; c <= in[2] && w < cap - 1; c++) out[w++] = c;
            in += 3;
            continue;
        }
        out[w++] = *in++;
    }
    out[w] = '\0';
}

int tu_tr(int argc, char **argv) {
    char flags[8];
    int first = getopts_pub(argc, argv, "ds", flags);
    char set1[256], set2[256];
    int del = strchr(flags, 'd') != NULL;
    int squeeze = strchr(flags, 's') != NULL;
    FILE *fp;
    char line[TU_LINE];
    const char *fileArg;

    if (first >= argc) { tu_out("usage: tr [-ds] SET1 [SET2] FILE"); return 2; }
    tr_expand(argv[first++], set1, sizeof(set1));
    set2[0] = '\0';
    if (!del && first < argc - 1) tr_expand(argv[first++], set2, sizeof(set2));
    if (first >= argc) { tu_out("tr: no input file"); return 2; }
    fileArg = argv[first];

    fp = open_arg("tr", fileArg);
    if (!fp) return 1;
    while (shfs_fgets(line, sizeof(line), fp)) {
        char out[TU_LINE];
        int w = 0, i;
        char last = '\0';
        chomp(line);
        for (i = 0; line[i]; i++) {
            const char *hit = strchr(set1, line[i]);
            char c = line[i];
            if (hit) {
                if (del) continue;
                if (set2[0]) {
                    int idx = (int)(hit - set1);
                    int n2 = (int)strlen(set2);
                    c = set2[idx < n2 ? idx : n2 - 1];
                }
                if (squeeze && c == last) continue;
            }
            if (w < TU_LINE - 1) out[w++] = c;
            last = c;
        }
        out[w] = '\0';
        tu_out(out);
    }
    fclose(fp);
    return 0;
}

/* ---- the small ones ---------------------------------------------------- */

int tu_nl(int argc, char **argv) {
    FILE *fp;
    char line[TU_LINE];
    long n = 0;
    if (argc < 2) { tu_out("usage: nl FILE"); return 2; }
    fp = open_arg("nl", argv[1]);
    if (!fp) return 1;
    while (shfs_fgets(line, sizeof(line), fp)) { chomp(line); tu_outf("%6ld\t%s\n", ++n, line); }
    fclose(fp);
    return 0;
}

int tu_rev(int argc, char **argv) {
    FILE *fp;
    char line[TU_LINE], out[TU_LINE];
    int i, n;
    if (argc < 2) { tu_out("usage: rev FILE"); return 2; }
    fp = open_arg("rev", argv[1]);
    if (!fp) return 1;
    while (shfs_fgets(line, sizeof(line), fp)) {
        chomp(line);
        n = (int)strlen(line);
        for (i = 0; i < n; i++) out[i] = line[n - 1 - i];
        out[n] = '\0';
        tu_out(out);
    }
    fclose(fp);
    return 0;
}

int tu_tac(int argc, char **argv) {
    int i;
    if (argc < 2) { tu_out("usage: tac FILE"); return 2; }
    if (load_lines("tac", argv[1]) != 0) return 1;
    for (i = gNLines - 1; i >= 0; i--) tu_out(gLineP[i]);
    free_lines();
    return 0;
}

/* tee FILE: copies its input file to another file AND to the display,
 * which is as close to the Unix meaning as a shell without pipes
 * allows. */
int tu_tee(int argc, char **argv) {
    FILE *in, *out;
    char line[TU_LINE], path[SH_PATH_MAX + 1];
    if (argc < 3) { tu_out("usage: tee SOURCE DEST"); return 2; }
    in = open_arg("tee", argv[1]);
    if (!in) return 1;
    sh_resolve(argv[2], path, sizeof(path));
    out = shfs_fopen(path, "w");
    if (!out) { fclose(in); tu_outf("tee: %s: cannot write\n", argv[2]); return 1; }
    while (shfs_fgets(line, sizeof(line), in)) {
        fputs(line, out);
        chomp(line);
        tu_out(line);
    }
    fclose(in); fclose(out);
    return 0;
}

int tu_fold(int argc, char **argv) {
    int width = 80, first = 1, i;
    FILE *fp;
    char line[TU_LINE];
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-w") && i + 1 < argc) { width = atoi(argv[++i]); first = i + 1; }
        else if (argv[i][0] == '-' && isdigit((unsigned char)argv[i][1])) { width = atoi(argv[i]+1); first = i + 1; }
        else { first = i; break; }
    }
    if (width < 1) width = 80;
    if (first >= argc) { tu_out("usage: fold [-w N] FILE"); return 2; }
    fp = open_arg("fold", argv[first]);
    if (!fp) return 1;
    while (shfs_fgets(line, sizeof(line), fp)) {
        int n, pos = 0;
        chomp(line);
        n = (int)strlen(line);
        if (!n) { tu_out(""); continue; }
        while (pos < n) {
            char chunk[TU_LINE];
            int take = (n - pos < width) ? n - pos : width;
            memcpy(chunk, line + pos, (size_t)take);
            chunk[take] = '\0';
            tu_out(chunk);
            pos += take;
        }
    }
    fclose(fp);
    return 0;
}

int tu_paste(int argc, char **argv) {
    FILE *a, *b;
    char la[TU_LINE], lb[TU_LINE];
    if (argc < 3) { tu_out("usage: paste FILE1 FILE2"); return 2; }
    a = open_arg("paste", argv[1]); if (!a) return 1;
    b = open_arg("paste", argv[2]); if (!b) { fclose(a); return 1; }
    for (;;) {
        char *ra = shfs_fgets(la, sizeof(la), a);
        char *rb = shfs_fgets(lb, sizeof(lb), b);
        if (!ra && !rb) break;
        if (ra) chomp(la); else la[0] = '\0';
        if (rb) chomp(lb); else lb[0] = '\0';
        tu_outf("%s\t%s\n", la, lb);
    }
    fclose(a); fclose(b);
    return 0;
}

int tu_basename(int argc, char **argv) {
    const char *p, *slash;
    char buf[SH_PATH_MAX + 1];
    if (argc < 2) { tu_out("usage: basename PATH [SUFFIX]"); return 2; }
    slash = strrchr(argv[1], '/');
    p = slash ? slash + 1 : argv[1];
    strncpy(buf, p, SH_PATH_MAX); buf[SH_PATH_MAX] = '\0';
    if (argc > 2) {
        int bl = (int)strlen(buf), sl = (int)strlen(argv[2]);
        if (bl > sl && strcmp(buf + bl - sl, argv[2]) == 0) buf[bl - sl] = '\0';
    }
    tu_out(buf);
    return 0;
}

int tu_dirname(int argc, char **argv) {
    char buf[SH_PATH_MAX + 1];
    char *slash;
    if (argc < 2) { tu_out("usage: dirname PATH"); return 2; }
    strncpy(buf, argv[1], SH_PATH_MAX); buf[SH_PATH_MAX] = '\0';
    slash = strrchr(buf, '/');
    if (!slash) { tu_out("."); return 0; }
    if (slash == buf) { tu_out("/"); return 0; }
    *slash = '\0';
    tu_out(buf);
    return 0;
}

int tu_seq(int argc, char **argv) {
    long first = 1, step = 1, last, i;
    if (argc == 2) last = atol(argv[1]);
    else if (argc == 3) { first = atol(argv[1]); last = atol(argv[2]); }
    else if (argc == 4) { first = atol(argv[1]); step = atol(argv[2]); last = atol(argv[3]); }
    else { tu_out("usage: seq [FIRST [STEP]] LAST"); return 2; }
    if (step == 0) { tu_out("seq: step cannot be zero"); return 1; }
    for (i = first; (step > 0) ? (i <= last) : (i >= last); i += step)
        tu_outf("%ld\n", i);
    return 0;
}

/* comm FILE1 FILE2 -- the three-column form, on files already sorted,
 * exactly as comm(1) requires. */
int tu_comm(int argc, char **argv) {
    FILE *a, *b;
    char la[TU_LINE], lb[TU_LINE];
    int ha, hb;
    if (argc < 3) { tu_out("usage: comm FILE1 FILE2  (both sorted)"); return 2; }
    a = open_arg("comm", argv[1]); if (!a) return 1;
    b = open_arg("comm", argv[2]); if (!b) { fclose(a); return 1; }
    ha = shfs_fgets(la, sizeof(la), a) != NULL; if (ha) chomp(la);
    hb = shfs_fgets(lb, sizeof(lb), b) != NULL; if (hb) chomp(lb);
    while (ha || hb) {
        int c;
        if (ha && !hb) c = -1;
        else if (!ha && hb) c = 1;
        else c = strcmp(la, lb);
        if (c < 0)      { tu_outf("%s\n", la);      ha = shfs_fgets(la, sizeof(la), a) != NULL; if (ha) chomp(la); }
        else if (c > 0) { tu_outf("\t%s\n", lb);    hb = shfs_fgets(lb, sizeof(lb), b) != NULL; if (hb) chomp(lb); }
        else            { tu_outf("\t\t%s\n", la);
                          ha = shfs_fgets(la, sizeof(la), a) != NULL; if (ha) chomp(la);
                          hb = shfs_fgets(lb, sizeof(lb), b) != NULL; if (hb) chomp(lb); }
    }
    fclose(a); fclose(b);
    return 0;
}
