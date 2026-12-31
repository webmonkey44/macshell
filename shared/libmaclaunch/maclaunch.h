/*
 * maclaunch.h -- the documents an application was launched with.
 *
 * Original to this project; permissive licence, so GPL code (nano) may
 * link it.
 *
 * A double-clicked Macintosh application gets no argv. The files the
 * user dropped on it, or double-clicked to launch it, arrive through
 * the Segment Loader instead: CountAppFiles / GetAppFiles / ClrAppFiles.
 *
 * WHY THAT AND NOT APPLE EVENTS
 * kAEOpenDocuments is the System 7 way and is what a modern Mac
 * application would use. CountAppFiles predates it, still works under
 * System 7, and works on a Macintosh Plus under System 6 -- which is
 * the machine this project exists for. Choosing the older mechanism
 * costs nothing and covers every Mac.
 *
 * The paths handed back are in this project's Unix form, so they can
 * be passed straight to a program expecting argv.
 */
#pragma once

/* How many documents the application was opened with. Zero when it was
 * launched on its own. */
int mac_launch_count(void);

/* Document `index` (0-based) as a Unix-style path, or NULL. The string
 * is owned by this module and stays valid for the session. */
const char *mac_launch_path(int index);

/* Fills a caller's argv with argv[0] followed by each document, and
 * returns the count -- so a main() written for a command line needs no
 * changes. `argv` must have room for max entries. */
int mac_launch_argv(const char *progname, char **argv, int max);

/* Tells the Finder the documents have been dealt with. Call once after
 * reading them: leaving them queued makes the next launch inherit
 * them. */
void mac_launch_done(void);
