/*
 * mactrace.c -- see mactrace.h.
 *
 * Original to this project; permissive licence so GPL code may link it.
 */

#include "mactrace.h"

#ifdef MAC_PORT

#include <MacTypes.h>
#include <Files.h>
#include <string.h>

/* 'ttxt'/'TEXT' so the file opens in SimpleText with a double-click.
 * A diagnostic nobody can read is not a diagnostic. */
#define TRACE_CREATOR  'ttxt'
#define TRACE_TYPE     'TEXT'

/* A Pascal string literal, because every File Manager call wants one.
 * The name says what it is to someone who finds it and has not read
 * this file: a startup that did not finish. */
static const unsigned char kName[] = "\pnano-startup-failed.txt";

static short gRef;        /* open refNum; 0 means no trail */
static int   gBegun;
static int   gDone;

/* vRefNum 0 and dirID 0 mean "the default volume and directory", which
 * at launch is the folder the application sits in. Asking the Process
 * Manager for the application's own FSSpec would be more exact, but
 * GetCurrentProcess is System 7 and this port still runs on System 6 --
 * where the trap is not there to call. The default directory is
 * correct for the one moment this is used and needs no version test.
 */
#define TRACE_VOL  0
#define TRACE_DIR  0L

void mtrace_begin(void) {
    if (gBegun) return;
    gBegun = 1;

    /* Any file left from a previous crash goes first: a trail from the
     * run before this one would be read as this run's. */
    HDelete(TRACE_VOL, TRACE_DIR, kName);
    HCreate(TRACE_VOL, TRACE_DIR, kName, TRACE_CREATOR, TRACE_TYPE);
    if (HOpenDF(TRACE_VOL, TRACE_DIR, kName, fsWrPerm, &gRef) != noErr)
        gRef = 0;                     /* no trail; everything else no-ops */
}

void mtrace(const char *stage) {
    long n;

    if (gDone || !gRef || !stage) return;

    n = (long)strlen(stage);
    if (n > 0) FSWrite(gRef, &n, stage);
    /* CR, not LF: this is a Macintosh text file and is meant to be
     * read in SimpleText. */
    n = 1;
    FSWrite(gRef, &n, "\r");

    /* THE FLUSH IS THE POINT. Without it the bytes sit in the file
     * system's cache and a bomb on the very next line loses them --
     * which would leave the trail one stage short of the crash, the
     * one stage that matters. */
    FlushVol(NULL, TRACE_VOL);
}

void mtrace_done(void) {
    if (gDone) return;
    gDone = 1;
    if (gRef) {
        FSClose(gRef);
        gRef = 0;
        FlushVol(NULL, TRACE_VOL);
    }
    HDelete(TRACE_VOL, TRACE_DIR, kName);
}

#else  /* not MAC_PORT */

/* The desktop builds have a terminal, a debugger and a core file. */
void mtrace_begin(void) { }
void mtrace(const char *stage) { (void)stage; }
void mtrace_done(void) { }

#endif /* MAC_PORT */
