/*
 * adventure_core.h -- shared API for Colossal Cave, now driven by the
 * REAL 350-point world data (shared/libadventurecore/advent_data.[ch],
 * generated from tools/reference/glorkz).
 *
 * The hand-written 63-room reconstruction that used to live here has
 * been retired: rooms, connections, objects, vocabulary, messages and
 * scoring all now come straight from the original data file, so the
 * world is consistent with the game this project ports.
 *
 * WHAT IS AND ISN'T FROM THE DATA FILE
 * ------------------------------------
 * glorkz is a DATA file. It defines the world completely -- every room
 * description, the full travel table, all 55 objects with their real
 * starting locations and property-state descriptions, the real
 * 5-character-truncated vocabulary, all 199 messages, and the scoring
 * thresholds. Those are now exact.
 *
 * It contains NO action logic. The rules deciding that the bird flees
 * from the rod, or that the dragon can be killed bare-handed, live in
 * the accompanying C source of the original port, not in glorkz. Those
 * special-case behaviours in this engine are therefore written to match
 * the original's documented behaviour, and are marked as such in
 * adventure_core.c. Everything else is data-driven.
 *
 * Frontend-agnostic as before: no stdio of its own (all output goes
 * through adv_puts()/adv_printf(), which each frontend implements) and
 * no blocking input (one line at a time via adv_process_line()).
 */
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>

#ifdef MAC_PORT
#include "mac_compat.h"   /* MAC_ARCH_STR -- utility shims only */
#endif
#include "debuglog.h"
#include "config.h"
#include "advent_data.h"

/* ---- Output abstraction: implemented by each frontend ---- */
void adv_puts(const char *s);
void adv_printf(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* Single shared debug flag (defined in adventure_core.c). */
extern int debugOn;

/* ---- Well-known room numbers (real numbering from the data file) ---- */
#define R_ROAD          1
#define R_HILL          2
#define R_BUILDING      3
#define R_VALLEY        4
#define R_SLIT          7
#define R_OUTSIDE_GRATE 8
#define R_BELOW_GRATE   9
#define R_COBBLE        10
#define R_DEBRIS        11
#define R_BIRD_CHAMBER  13
#define R_TOP_SMALL_PIT 14
#define R_HALL_MISTS    15
#define R_NUGGET_ROOM   18
#define R_HALL_MT_KING  19
#define R_Y2            33
#define R_PLOVER_ROOM   100
#define R_DARK_ROOM     101

/* ---- Well-known object numbers (real numbering from the data file) ---- */
#define O_KEYS      1
#define O_LAMP      2
#define O_GRATE     3
#define O_CAGE      4
#define O_ROD       5
#define O_ROD2      6
#define O_BIRD      8
#define O_DOOR      9
#define O_PILLOW    10
#define O_SNAKE     11
#define O_FISSURE   12
#define O_TABLET    13
#define O_CLAM      14
#define O_OYSTER    15
#define O_FOOD      19
#define O_BOTTLE    20
#define O_WATER     21
#define O_OIL       22
#define O_MIRROR    23
#define O_PLANT     24
#define O_PLANT2    25
#define O_AXE       28
#define O_CHASM     32
#define O_TROLL2    34
#define O_VEND      38
#define O_BATTERIES 39
#define O_MAGAZINE  16
#define O_STEPS      7
#define O_DRAGON    31
#define O_TROLL     33
#define O_BEAR      35
#define O_NUGGET    50
#define O_DIAMONDS  51
#define O_SILVER    52
#define O_JEWELRY   53
#define O_COINS     54
#define O_CHEST     55
#define O_EGGS      56
#define O_TRIDENT   57
#define O_VASE      58
#define O_EMERALD   59
#define O_PYRAMID   60
#define O_PEARL     61
#define O_RUG       62
#define O_SPICES    63
#define O_CHAIN     64

#define O_FIRST_TREASURE 50
#define O_LAST_TREASURE  64

#define CARRIED   -1
#define NOWHERE    0
#define MAX_DEATHS 3

/* ---- Game state ---- */
extern int player_room;      /* current location */
extern int old_room;
extern int game_over;        /* 0 = playing, 1 = won, -1 = dead, 2 = quit */
extern int score;
extern int moves;
extern int deaths;
extern int lamp_on;
extern int lamp_turns;
extern int dark_warned;
extern int turns_underground;

/* Object state: place[] is a room number, CARRIED or NOWHERE.
 * place2[] is the second location of the two-place fixed objects
 * (grate, steps, fissure, dragon, troll...) exactly as the data file
 * defines them. prop[] indexes each object's property-state text. */
extern int obj_place[ADV_OBJ_LIMIT + 1];
extern int obj_place2[ADV_OBJ_LIMIT + 1];
extern int obj_prop[ADV_OBJ_LIMIT + 1];
/* Runtime "anchored" flag. Distinct from AdvObject.immovable, which is
 * the data file's static marker: the vase, chain, axe and bear all
 * change whether they can be picked up during play (fixed[] in the
 * original). */
extern int obj_fixed[ADV_OBJ_LIMIT + 1];
extern int holding_count;      /* the original's holdng; limit is 7 */
#define ADV_CARRY_LIMIT 7

/* Dwarves and the pirate (subr.c fdwarf()). Indices 1..5 are dwarves,
 * index 6 is the pirate -- the original's dloc[]/odloc[]/dseen[]. */
#define ADV_NDWARVES 6
extern int dwarf_loc[ADV_NDWARVES + 1];
extern int dwarf_oldloc[ADV_NDWARVES + 1];
extern int dwarf_seen[ADV_NDWARVES + 1];
extern int dflag;        /* 0 none, 1 armed, 2+ active */
extern int dkill;
extern int closing_now;  /* closng */
extern int cave_closed;  /* closed */

#define ADV_CHLOC   114  /* where the pirate hides his chest */
#define ADV_CHLOC2  140
#define ADV_DALTLC   18  /* alternate dwarf start */

/* Hints (subr.c checkhints). hint_taken[] costs points at scoring
 * time; hint_timer[] counts turns loitered in the relevant room. */
#define ADV_MAX_HINT 10
extern int hint_taken[ADV_MAX_HINT + 1];
extern int hint_timer[ADV_MAX_HINT + 1];

/* The blast bonus (main.c 9230 / done.c). 0 = never blasted. */
extern int endgame_bonus;

/* Save / restore. Uses a plain text file via libcommon's textfile API
 * rather than the original's raw binary dump, so a saved game stays
 * readable and portable across the 68k and PowerPC builds. */
int adv_save_game(const char *path);
int adv_restore_game(const char *path);

/* ---- Core API ---- */
void reset_world(void);
void describe_room(int verbose);
int  count_treasures(void);     /* treasures deposited in the building */
int  total_treasures(void);     /* 15, straight from the data file */
void player_died(const char *reason);
int  object_here(int obj);      /* carried or present in this room */

/* Parses one input line into a verb/object pair using the REAL
 * vocabulary (words truncated to 5 characters, as the original does).
 * Returns 1 if a usable command was recognised. */
int  parse_command(char *buf, int *verb_id, int *obj_idx);
void do_verb(int verb_id, int obj_idx, char *arg);

/* Per-turn helpers, so both frontends share identical turn handling. */
void adv_begin_turn(void);
int  adv_process_line(char *line);

void adv_print_banner(void);
void adv_print_instructions(void);
void adv_print_game_over_summary(void);

/* Current score, and (if outMax is non-NULL) the maximum obtainable.
 * Transcribed from the original's done.c; the maximum is 350. */
long adv_score(long *outMax);

/* Lists the action verbs the ACTIVE campaign understands, in columns.
 *
 * Deliberately verbs only. Object words are excluded because they
 * would enumerate every item in the game, and MOTION words are
 * excluded because the magic words (XYZZY, PLUGH, PLOVER and the
 * campaigns' own equivalents) live in that class -- printing them
 * would hand over puzzle solutions. This says what you can DO, never
 * what exists or where. */
void adv_list_verbs(void);

/* Prints a message from the real message table (section 6). */
void adv_message(int num);
