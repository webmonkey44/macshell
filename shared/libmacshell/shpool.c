/*
 * shpool.c -- see shpool.h.
 *
 * Allocations are aligned to 4 bytes: the 68020 and later fault on
 * misaligned word access, and pointer arrays are allocated from here.
 */

#include "shpool.h"
#include <stddef.h>

static char gPool[SH_POOL_SIZE];
static int  gUsed;
static int  gPeak;

char *shpool_alloc(int bytes) {
    char *p;
    if (bytes <= 0) return NULL;
    bytes = (bytes + 3) & ~3;                 /* keep everything aligned */
    if (gUsed + bytes > SH_POOL_SIZE) return NULL;
    p = gPool + gUsed;
    gUsed += bytes;
    if (gUsed > gPeak) gPeak = gUsed;
    return p;
}

int  shpool_mark(void) { return gUsed; }

void shpool_release(int mark) {
    /* Guard against a release that would "free" memory never taken:
     * a mismatched pair would otherwise hand the same bytes out twice. */
    if (mark >= 0 && mark <= gUsed) gUsed = mark;
}

int shpool_used(void) { return gUsed; }
int shpool_size(void) { return SH_POOL_SIZE; }
int shpool_peak(void) { return gPeak; }
