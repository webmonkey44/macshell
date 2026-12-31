/*
 * advent_truth.h -- GENERATED FILE, DO NOT EDIT BY HAND.
 *
 * Real ground truth for the 1977 Crowther & Woods 350-point
 * Colossal Cave, extracted from the original data file by
 * tools/gen_compliance.py. Re-run that script to regenerate.
 *
 * Source: tools/reference/glorkz (from Jim Gillogly's BSD C port,
 * shipped in bsd-games as adventure/glorkz).
 *
 * Kept deliberately small: constants only, no room text. Adding
 * the real 140 room descriptions here would put ~50KB of static
 * data into a Classic Mac app.
 */
#pragma once

/* --- scale of the original --- */
#define TRUTH_ROOM_COUNT      140
#define TRUTH_TREASURE_COUNT  15
#define TRUTH_VOCAB_TRUNCATION 5  /* words truncated to 5 chars */

/* --- real room numbers referenced by the magic-word tests --- */
#define TRUTH_ROOM_BUILDING    3
#define TRUTH_ROOM_DEBRIS     11
#define TRUTH_ROOM_Y2         33
#define TRUTH_ROOM_PLOVER    100

/* --- magic word endpoints, straight from the travel table --- */
/* XYZZY  : 3->11, 11->3 */
/* PLUGH  : 3->33, 33->3 */
/* PLOVER : 33->100, 100->33, 101->100 */
#define TRUTH_XYZZY_PAIR    { 3, 11 }
#define TRUTH_PLUGH_PAIR    { 3, 33 }
#define TRUTH_PLOVER_PAIR   { 33, 100 }

/* --- the original's 15 treasures (5-char vocabulary forms) --- */
#define TRUTH_TREASURE_WORDS { "gold", "diamo", "silve", "jewel", "coins", "chest", "eggs", "tride", "vase", "emera", "plati", "pearl", "rug", "spice", "chain" }

