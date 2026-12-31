/*
 * advent_campaign2.h -- GENERATED FILE, DO NOT EDIT BY HAND.
 *
 * Campaign 2, emitted by tools/gen_campaign2.py as a DELTA against
 * campaign 1. Only what actually differs is stored here; everything
 * identical is shared with campaign 1 by pointer at runtime, which is
 * what keeps a second campaign down to a few hundred bytes instead of
 * another ~62K of duplicated tables.
 */
#pragma once

#include "advent_data.h"

/* One overridden room description. */
typedef struct {
    short       room;
    const char *longDesc;
} AdvRoomOverride;

/* One added vocabulary word, mapped onto an id the shared vocabulary
 * already understands, so no new engine logic is needed. */
typedef struct {
    const char *word;
    short       id;
} AdvExtraWord;

extern const AdvRoomOverride campaign2_rooms[];
extern const int             campaign2_room_count;
extern const AdvExtraWord    campaign2_words[];
extern const int             campaign2_word_count;
extern const char * const    campaign2_name;
