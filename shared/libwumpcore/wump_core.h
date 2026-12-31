/*
 * wump_core.h -- shared types, globals, and API for Hunt the Wumpus's
 * core gameplay logic (shared/libwumpcore).
 *
 * Frontend-agnostic, same design as adventure_core.h: no stdio output
 * of its own (everything goes through wu_puts()/wu_printf(), which
 * wump/ and wumpNative/ each implement differently) and no blocking
 * reads of its own -- the arrow-shooting sub-dialogue (how many
 * rooms, then each room in turn) is a small resumable state machine
 * inside wu_feed_line() rather than calling fgets() directly, so a
 * native event-driven frontend can drive it one line at a time
 * exactly like the console frontend does.
 */
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#ifdef MAC_PORT
#include "mac_compat.h"  /* MAC_ARCH_STR etc -- no Toolbox/windowing dependency */
#endif
#include "debuglog.h"
#include "config.h"

#define MAX_ARROW_SHOT_DISTANCE  6
#define MAX_LINKS_IN_ROOM        25
#define MAX_ROOMS_IN_CAVE        250
#define ROOMS_IN_CAVE            20
#define MIN_ROOMS_IN_CAVE        10
#define LINKS_IN_ROOM            3
#define NUMBER_OF_ARROWS         5
#define PIT_COUNT                3
#define BAT_COUNT                3
#define EASY                     1
#define HARD                     2

/* ---- Output abstraction (see adventure_core.h for the rationale) ---- */
void wu_puts(const char *s);
void wu_printf(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* Shared debug-logging flag -- exactly one definition (wump_core.c),
 * read/written by both frontends and the library alike. */
extern int debugOn;

/* ---- Game state (defined in wump_core.c) ---- */
struct room_t {
    int  exits[MAX_LINKS_IN_ROOM];
    int  exit_count;
    int  has_wumpus;
    int  has_bat;
    int  has_pit;
};

extern struct room_t cave[MAX_ROOMS_IN_CAVE];
extern int player_room;
extern int wumpus_room;
extern int arrows_left;
extern int num_rooms;
extern int difficulty;
extern int game_over;

/* ---- API ---- */

/* Starts a fresh game: builds the cave, places hazards, resets
 * arrows/game_over, and prints the banner + first room description. */
void wu_reset_world(void);

/* Feed one line of player input (whatever the console fgets()'d or
 * the native frontend's input box submitted). Internally tracks
 * whether it's a top-level command or a follow-up answer to the
 * arrow-shooting sub-dialogue. Returns 1 if the game should continue,
 * 0 if game_over is now set. */
int wu_feed_line(const char *line);
