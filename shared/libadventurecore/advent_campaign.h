/*
 * advent_campaign.h -- campaign selection with shared assets.
 *
 * A "campaign" is a world the engine can play. Campaign 1 owns the full
 * generated tables (advent_data.[ch], ~62K); any further campaign is
 * stored as a DELTA against it and shares everything identical by
 * pointer. That is the whole point: on a Classic Mac running in a 768K
 * partition, duplicating the world tables per campaign would be
 * ruinous, whereas campaign 2 costs about a kilobyte.
 *
 * Lookups go through the accessors below rather than touching
 * advent_rooms[]/advent_vocab[] directly, so the engine is unaware of
 * which campaign is active.
 *
 * HONEST NOTE: the two campaigns currently shipped are the same
 * 350-point Adventure. Campaign 2 is the NetBSD revision, whose data
 * differs from the Gillogly original in three lines of cosmetic
 * capitalisation, with a byte-identical vocabulary and no behavioural
 * change in its C source. It exercises the mechanism and adds extra
 * keywords, but it is not a different adventure. Drop a genuinely
 * different data file into tools/gen_campaign2.py and the same
 * machinery carries it.
 */
#pragma once

#include "advent_data.h"
#include "advent_campaign2.h"

/* Campaign 0 is compiled in; the rest are data files loaded at runtime
 * (see advent_loader.h for why they are not compiled in). */
#define ADV_CAMPAIGN_COUNT 5
#define ADV_CAMPAIGN_1        0   /* Woods 350, built in */
#define ADV_CAMPAIGN_2        1   /* NetBSD revision, delta on campaign 1 */
#define ADV_CAMPAIGN_WOODS430 2   /* Woods 430   -- classic dialect  */
#define ADV_CAMPAIGN_MCDO551  3   /* McDonald 551 -- symbolic dialect */
#define ADV_CAMPAIGN_LONG751  4   /* Long 751     -- symbolic dialect */

/* Data file for a campaign, or NULL if it is built in. */
const char *adv_campaign_file(int campaign);

/* 1 if the campaign is playable right now: built-in campaigns always
 * are, file-backed ones only when their data file is present. */
int adv_campaign_available(int campaign);

/* Currently selected campaign (ADV_CAMPAIGN_*). Changing it resets the
 * world, since object and room state are campaign-specific. */
extern int adv_campaign;

/* Human-readable name, for menus and the save file. */
const char *adv_campaign_name(int campaign);

/* Select a campaign and start a fresh game in it. Returns 1 on success. */
int adv_set_campaign(int campaign);

/* Room text for the active campaign: campaign 2's overrides first,
 * otherwise the shared table. */
const char *adv_room_long(int room);
const char *adv_room_short(int room);

/* Vocabulary lookup for the active campaign: the shared table first,
 * then any words the campaign adds. Returns -1 if unknown. */
int adv_lookup_word(const char *truncated);
