/*
 * mactrace.h -- a breadcrumb trail for a startup that never finishes.
 *
 * WHY THIS EXISTS
 * When a Classic Mac application bombs -- "Sorry, a system error
 * occurred", error type 2 -- the machine tells you nothing except that
 * it happened. There is no console to have printed to, no core file,
 * and the screen the program was about to draw on is now the bomb box.
 * Without MacsBug there is no stack either. Diagnosing a crash that
 * happens BEFORE the first frame is drawn therefore came down to
 * guessing, rebuilding, and asking someone to try again -- which is
 * exactly how the PowerPC nano launch failure was being chased.
 *
 * So the program leaves a trail on disk instead. Each stage of startup
 * appends one line and flushes the volume, so the bytes are committed
 * before the next stage can crash. If the program gets all the way to
 * waiting for its first keystroke, the file is DELETED.
 *
 * That is the design decision worth stating: the trail is not a log
 * that accumulates, and it is not something to switch on. It exists
 * only while startup is in progress, so its mere PRESENCE after a
 * crash is the report, and its last line names the last stage reached.
 * A successful run leaves nothing behind and needs no configuration --
 * which matters, because a diagnostic you have to enable before the
 * crash is a diagnostic you never have enabled when it happens.
 *
 * Written with the File Manager directly (HCreate/HOpenDF/FSWrite),
 * not stdio. stdio is one of the things under suspicion during
 * startup, and a diagnostic must not depend on the layer it is there
 * to diagnose.
 *
 * The file lands in the default directory, which at launch is the
 * folder the application was started from.
 */
#pragma once

/* Starts a fresh trail. Safe to call more than once; the second call
 * is ignored, so a library that traces does not have to know whether
 * the application already began. */
void mtrace_begin(void);

/* Appends one stage name and commits it to disk. `stage` is a short
 * plain-C string -- a fixed label, not a formatted message: this runs
 * before the program is known to be healthy and must not allocate. */
void mtrace(const char *stage);

/* Startup finished: closes and DELETES the trail. Called once the
 * program is demonstrably alive -- for an editor, when it first sits
 * waiting for a key. Later calls do nothing, and mtrace() after this
 * point is ignored, so an idle hook may call it on every pass. */
void mtrace_done(void);
