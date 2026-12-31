/*
 * boottrace.h -- startup trace: where did the program get to?
 *
 * bt_start() makes "<name> startup log" in the program's folder (empty
 * each launch) with the system and memory state. bt_mark() adds one
 * line per step. Every line is written, closed and the volume flushed,
 * so after a crash or a bomb the last line shows the last step reached.
 *
 * Always on: it is a few hundred bytes per launch. On a locked volume
 * (a CD) the file cannot be made and the calls do nothing.
 */
#ifndef LIBCOMMON_BOOTTRACE_H
#define LIBCOMMON_BOOTTRACE_H

#ifdef __cplusplus
extern "C" {
#endif

void bt_start(const char *name);
void bt_mark(const char *step);

#ifdef __cplusplus
}
#endif

#endif
