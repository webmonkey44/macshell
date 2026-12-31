/*
 * shregex.h -- see shregex.c.
 *
 * A small POSIX Basic Regular Expression matcher, shared by grep and
 * sed. Supports ^ $ . * [abc] [^abc] [a-z] and backslash escapes.
 * Back-references, \{n,m\} intervals and alternation are deliberately
 * absent -- they need saved backtracking state, and unbounded
 * recursion is a real hazard on a machine with a few hundred K.
 */
#pragma once

/* Non-zero if `s` contains a match for `pat`. */
int shre_match(const char *pat, const char *s);

/* Locates the leftmost match, filling `start` and `len` with its
 * offset and length. Returns 0 if there is none. `s` must be writable:
 * the search terminates it temporarily while testing candidate spans,
 * restoring it before returning. */
int shre_find(const char *pat, const char *s, int *start, int *len);
