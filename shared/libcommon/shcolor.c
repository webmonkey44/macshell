/*
 * shcolor.c -- see shcolor.h.
 *
 * Deliberately handles only SGR sequences of the form ESC [ N m (and
 * ESC [ N ; M m), because that is all the shell emits. Anything else
 * beginning with ESC [ is skipped to its terminating letter rather
 * than being printed as gibberish, which is the safe failure.
 */

#include "shcolor.h"
#include <string.h>
#include <stdio.h>

static int gEnabled = 1;

void shc_set_enabled(int on) { gEnabled = on ? 1 : 0; }
int  shc_enabled(void)       { return gEnabled; }

const char *shc_seq(int sgr) {
    /* A small rotating set of buffers, so several calls can appear in
     * one printf argument list without clobbering each other. */
    static char buf[4][12];
    static int which;
    char *b;
    if (!gEnabled) return "";
    b = buf[which++ & 3];
    sprintf(b, "\033[%dm", sgr);
    return b;
}

/* True if `s` points at an escape sequence; sets *len to its length
 * and *sgr to the code it selects (or -1 if it is not an SGR). */
static int scan_escape(const char *s, int *len, int *sgr) {
    int i = 0, val = 0, seen = 0;
    if (s[0] != '\033' || s[1] != '[') return 0;
    i = 2;
    val = 0; seen = 0;
    while (s[i] >= '0' && s[i] <= '9') { val = val * 10 + (s[i] - '0'); i++; seen = 1; }
    /* a second parameter, as in ESC[1;34m -- take the last, which is
     * the colour in every sequence this shell produces */
    while (s[i] == ';') {
        i++;
        val = 0; seen = 0;
        while (s[i] >= '0' && s[i] <= '9') { val = val * 10 + (s[i] - '0'); i++; seen = 1; }
    }
    if (s[i] == '\0') { *len = i; *sgr = -1; return 1; }
    *len = i + 1;
    *sgr = (s[i] == 'm' && seen) ? val : -1;
    return 1;
}

int shc_strip(char *s) {
    char *r = s, *w = s;
    while (*r) {
        int len, sgr;
        if (scan_escape(r, &len, &sgr)) { r += len; continue; }
        *w++ = *r++;
    }
    *w = '\0';
    return (int)(w - s);
}

/* Sorts an SGR code into the attribute it sets. */
static void apply_code(int code, int *fg, int *bg) {
    if (code == SHC_RESET)                { *fg = SHC_RESET; *bg = SHC_RESET; }
    else if (code >= 40 && code <= 47)    { *bg = code; }
    else                                  { *fg = code; }
}

const char *shc_next_run2(const char **p, int *fg, int *bg, int *len) {
    const char *s = *p;
    const char *start;
    int n = 0;

    /* consume any escapes at the current position first, so a run
       always begins with real text */
    for (;;) {
        int elen, code;
        if (!*s) { *p = s; return NULL; }
        if (!scan_escape(s, &elen, &code)) break;
        if (code >= 0) apply_code(code, fg, bg);
        s += elen;
    }

    start = s;
    while (*s) {
        int elen, code;
        if (scan_escape(s, &elen, &code)) break;
        s++; n++;
    }
    *p = s;
    *len = n;
    return n ? start : NULL;
}

/* The original single-attribute walk, kept exactly as it behaved. It
   reports whichever code came last, background included, which is all
   the frontends that use it ever showed. */
const char *shc_next_run(const char **p, int *sgr, int *len) {
    int fg = *sgr, bg = SHC_RESET;
    const char *r = shc_next_run2(p, &fg, &bg, len);
    /* A background seen on its own is still what this caller would
       previously have been handed. */
    *sgr = (bg != SHC_RESET) ? bg : fg;
    return r;
}
