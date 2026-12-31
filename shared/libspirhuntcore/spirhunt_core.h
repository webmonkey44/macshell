/*
 * spirhunt_core.h -- shared types, globals, and API for SpiRHunt's
 * (BSD Trek) core gameplay logic (shared/libspirhuntcore).
 *
 * Frontend-agnostic, same design as adventure_core.h/wump_core.h: no
 * stdio output of its own (everything goes through
 * sh_puts()/sh_printf()) and no blocking reads of its own -- Phasers,
 * Torpedoes, Warp, and Shields each need one or two follow-up numeric
 * answers, so those are small resumable state machines inside
 * sh_feed_line() rather than calling getintpar()/fgets() directly.
 */
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#ifdef MAC_PORT
#include "mac_compat.h"  /* MAC_ARCH_STR etc -- no Toolbox/windowing dependency */
#endif
#include "debuglog.h"
#include "config.h"

/* ---- Galaxy constants ---- */
#define QUAD_SIZE    8      /* quadrants per side */
#define SECT_SIZE    8      /* sectors per quadrant side */
#define MAX_KLINGONS 40
#define MAX_STARBASES 6
#define MAX_STARS    200
#define INITIAL_ENERGY  5000
#define INITIAL_TORPS   10
#define INITIAL_SHIELDS 0

/* ---- Map symbols ---- */
#define SYM_EMPTY   '.'
#define SYM_STAR    '*'
#define SYM_BASE    'B'
#define SYM_SHIP    'E'
#define SYM_KLINGON 'K'

/* ---- Quadrant info ---- */
typedef struct {
    int klingons;
    int starbases;
    int stars;
    int scanned;
} Quadrant;

/* ---- Klingon ---- */
typedef struct {
    int qrow, qcol;   /* quadrant */
    int srow, scol;   /* sector */
    int energy;
    int alive;
} Klingon;

/* ---- Output abstraction (see adventure_core.h for the rationale) ---- */
void sh_puts(const char *s);
void sh_printf(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* Shared debug-logging flag -- exactly one definition
 * (spirhunt_core.c), read/written by both frontends and the library
 * alike. */
extern int debugOn;

/* ---- Game state (defined in spirhunt_core.c) ---- */
extern Quadrant galaxy[QUAD_SIZE][QUAD_SIZE];
extern Klingon  klingons[MAX_KLINGONS];
extern int      n_klingons;

extern int  ship_qr, ship_qc;   /* ship quadrant */
extern int  ship_sr, ship_sc;   /* ship sector   */
extern int  energy, torpedoes, shields;
extern int  stardate, end_stardate;
extern int  game_over;
extern int  total_klingons;
extern char sector[SECT_SIZE][SECT_SIZE];

/* ---- API ---- */

/* Starts a fresh game: builds the galaxy, places the ship, resets
 * energy/torpedoes/shields/stardate/game_over, and prints the banner,
 * help, and initial sector map. */
void sh_reset_world(void);

/* Feed one line of player input. Internally tracks whether it's a
 * top-level command (P/T/W/S/L/R/Q/?) or a follow-up answer to
 * Phasers/Torpedoes/Warp/Shields' numeric prompt(s). Returns 1 if the
 * game should continue, 0 if game_over is now set. */
int sh_feed_line(const char *line);
