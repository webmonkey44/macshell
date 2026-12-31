/*
 * advent_campaign.c -- see advent_campaign.h.
 */

#include "advent_campaign.h"
#include "adventure_core.h"
#include <string.h>
#include "advent_loader.h"
#include "textfile.h"

int adv_campaign = ADV_CAMPAIGN_1;

/* Name, and the data file each campaign needs (NULL = compiled in).
 * The files live beside the application. */
static const struct {
    const char *name;
    const char *file;
} kCampaigns[ADV_CAMPAIGN_COUNT] = {
    { "Woods 350-point (built in)",   NULL              },
    { "Woods 350 (NetBSD revision)",  NULL              },
    { "Woods 430-point",              "woods430.dat"    },
    { "McDonald 551-point",           "mcdonald551.dat" },
    { "Long 751-point",               "long751.dat"     },
};

const char *adv_campaign_name(int campaign) {
    dlog_write_chk(debugOn, "adv_campaign_name %s", MAC_ARCH_STR);
    if (campaign < 0 || campaign >= ADV_CAMPAIGN_COUNT) return "?";
    if (campaign == ADV_CAMPAIGN_2) return campaign2_name;
    return kCampaigns[campaign].name;
}

const char *adv_campaign_file(int campaign) {
    if (campaign < 0 || campaign >= ADV_CAMPAIGN_COUNT) return NULL;
    return kCampaigns[campaign].file;
}

int adv_campaign_available(int campaign) {
    dlog_write_chk(debugOn, "adv_campaign_available %s", MAC_ARCH_STR);
    const char *f = adv_campaign_file(campaign);
    if (!f) return 1;                      /* built in */
    if (!textfile_select(f)) return 0;
    return textfile_exists();
}

int adv_set_campaign(int campaign) {
    dlog_write_chk(debugOn, "adv_set_campaign %s", MAC_ARCH_STR);
    const char *file;
    if (campaign < 0 || campaign >= ADV_CAMPAIGN_COUNT) return 0;

    file = adv_campaign_file(campaign);
    if (file) {
        /* A file-backed campaign replaces the whole world. If it will
         * not load, stay where we are rather than leaving the engine
         * pointing at a half-built world. */
        if (!adv_load_world(file)) return 0;
    } else if (adv_world_is_loaded()) {
        adv_unload_world();    /* back to the compiled-in tables */
    }

    adv_campaign = campaign;
    reset_world();          /* object/room state is campaign-specific */
    return 1;
}

/* Campaign 2 stores only the rooms whose text differs; anything not
 * listed falls through to the shared table. The override list is tiny
 * (three entries), so a linear scan is cheaper than any index. */
static const char *room_override(int room) {
    int i;
    if (adv_campaign != ADV_CAMPAIGN_2) return NULL;
    for (i = 0; i < campaign2_room_count; i++)
        if (campaign2_rooms[i].room == room)
            return campaign2_rooms[i].longDesc;
    return NULL;
}

const char *adv_room_long(int room) {
    const char *o;
    if (room < 1 || room > ADV_MAX_ROOM) return NULL;
    o = room_override(room);
    if (o) return o;
    return advent_rooms[room].longDesc;
}

const char *adv_room_short(int room) {
    if (room < 1 || room > ADV_MAX_ROOM) return NULL;
    /* No campaign currently overrides short descriptions; when one
     * does, mirror room_override() here. */
    return advent_rooms[room].shortDesc;
}

int adv_lookup_word(const char *truncated) {
    int i;
    for (i = 0; i < advent_vocab_count; i++)
        if (strcmp(advent_vocab[i].word, truncated) == 0)
            return advent_vocab[i].id;
    if (adv_campaign == ADV_CAMPAIGN_2) {
        for (i = 0; i < campaign2_word_count; i++)
            if (strcmp(campaign2_words[i].word, truncated) == 0)
                return campaign2_words[i].id;
    }
    return -1;
}
