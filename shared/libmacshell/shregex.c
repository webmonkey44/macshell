/*
 * shregex.c/h -- a small POSIX Basic Regular Expression engine.
 *
 * Written because grep was doing plain substring matching and sed
 * cannot exist without one. Supports the BRE constructs that carry
 * almost all real use:
 *
 *     ^   $   .   *   [abc]   [^abc]   [a-z]   \.  \*  \[  \\
 *
 * Deliberately NOT supported: \( \) back-references, \{n,m\} intervals,
 * and alternation. Each needs a backtracking machine with saved state,
 * and on a machine with a few hundred K the recursion depth is a real
 * risk rather than a theoretical one. Anything unsupported is treated
 * as a literal, which fails safe: a pattern either matches what the
 * user meant or matches nothing, never something surprising.
 *
 * MEMORY: matching is done directly against the pattern string with no
 * compilation step and no allocation. The recursion is bounded by the
 * pattern length, not the input length, so a long file cannot deepen
 * it.
 */

#include "shregex.h"
#include <string.h>

/* Does `c` match the bracket expression starting at *pp?
 * Advances *pp past the closing ']'. */
static int match_class(const char **pp, char c) {
    const char *p = *pp + 1;         /* past '[' */
    int negate = 0, found = 0;

    if (*p == '^') { negate = 1; p++; }
    /* A ']' immediately after the '[' or '^' is a literal, per POSIX. */
    if (*p == ']') { if (c == ']') found = 1; p++; }

    while (*p && *p != ']') {
        if (p[1] == '-' && p[2] && p[2] != ']') {
            if ((unsigned char)c >= (unsigned char)p[0] &&
                (unsigned char)c <= (unsigned char)p[2]) found = 1;
            p += 3;
            continue;
        }
        if (*p == c) found = 1;
        p++;
    }
    if (*p == ']') p++;
    *pp = p;
    return negate ? !found : found;
}

/* Length of the single pattern item at p (a literal, an escape, a dot
 * or a whole bracket expression). */
static int item_len(const char *p) {
    if (*p == '\\' && p[1]) return 2;
    if (*p == '[') {
        const char *q = p + 1;
        if (*q == '^') q++;
        if (*q == ']') q++;
        while (*q && *q != ']') q++;
        return (int)((*q ? q + 1 : q) - p);
    }
    return 1;
}

/* Does one pattern item match one character? */
static int item_match(const char *p, char c) {
    if (*p == '\\' && p[1]) return p[1] == c;
    if (*p == '[') { const char *q = p; return match_class(&q, c); }
    if (*p == '.') return c != '\0';
    return *p == c;
}

static int match_here(const char *pat, const char *s);

/* `item` repeated zero or more times, then the rest of the pattern.
 * Greedy with backtracking, which is what BRE specifies. */
static int match_star(const char *item, const char *pat, const char *s) {
    const char *start = s;
    while (*s && item_match(item, *s)) s++;
    /* walk back until the remainder matches */
    for (;;) {
        if (match_here(pat, s)) return 1;
        if (s == start) return 0;
        s--;
    }
}

static int match_here(const char *pat, const char *s) {
    if (!*pat) return 1;
    if (pat[0] == '$' && !pat[1]) return *s == '\0';
    {
        int len = item_len(pat);
        if (pat[len] == '*') return match_star(pat, pat + len + 1, s);
        if (*s && item_match(pat, *s)) return match_here(pat + len, s + 1);
    }
    return 0;
}

int shre_match(const char *pat, const char *s) {
    if (!pat || !s) return 0;
    if (*pat == '^') return match_here(pat + 1, s);
    do {
        if (match_here(pat, s)) return 1;
    } while (*s++);
    return 0;
}

int shre_find(const char *pat, const char *s, int *start, int *len) {
    const char *p = s;
    int anchored = (*pat == '^');
    const char *pp = anchored ? pat + 1 : pat;

    do {
        /* Find the shortest match at this position by extending the
         * end, which is what a substitution needs: it must know the
         * span, not merely that one exists. */
        int n;
        for (n = 0; ; n++) {
            char saved;
            int ok;
            if (!p[n] && n) { /* allow matching to end of string */ }
            saved = ((char *)p)[n];
            ((char *)p)[n] = '\0';
            ok = match_here(pp, p);
            ((char *)p)[n] = saved;
            if (ok) {
                *start = (int)(p - s);
                *len = n;
                return 1;
            }
            if (!p[n]) break;
        }
        if (anchored) return 0;
    } while (*p++);
    return 0;
}
