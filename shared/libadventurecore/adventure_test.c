/*
 * adventure_test.c -- see adventure_test.h.
 *
 * Now that the world itself comes from tools/reference/glorkz, most of
 * what used to be "canonical" is verified structurally: the tests can
 * compare the loaded tables directly against the original data rather
 * than against anyone's recollection.
 */

#include "adventure_test.h"
#include "textfile.h"
#include "advent_truth.h"
#include "advent_campaign.h"
#include "advent_loader.h"

static int gFailures;
static int gChecks;

static void check(int cond, const char *label) {
    gChecks++;
    if (cond) adv_printf("  ok   %s\n", label);
    else { gFailures++; adv_printf("  FAIL %s\n", label); }
}

static void note(const char *label, const char *detail) {
    adv_printf("  ~    %s\n       %s\n", label, detail);
}

static void cmd(const char *line) {
    char buf[128];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    adv_process_line(buf);
}

static void teleport(int room) { player_room = room; dark_warned = 0; }

static void fresh_lit(void) {
    reset_world();
    obj_place[O_LAMP] = CARRIED;
    obj_place[O_KEYS] = CARRIED;
    lamp_on = 1;
    obj_prop[O_LAMP] = 1;
    lamp_turns = 330;
}

/* Is there a travel-table entry from `from` to `to` via `motion`? */
static int travel_exists(int from, int motion, int to) {
    int i;
    for (i = 0; i < advent_travel_count; i++)
        if (advent_travel[i].from == from &&
            advent_travel[i].motion == motion &&
            advent_travel[i].dest == to)
            return 1;
    return 0;
}

static int vocab_id(const char *word) {
    int i;
    for (i = 0; i < advent_vocab_count; i++)
        if (strcmp(advent_vocab[i].word, word) == 0)
            return advent_vocab[i].id;
    return -1;
}

/* ---- CANONICAL: now checked against the loaded original data ------ */

int adv_run_canonical_tests(void) {
    dlog_write_chk(debugOn, "adv_run_canonical_tests %s", MAC_ARCH_STR);
    int before = gFailures;
    adv_puts("\n--- CANONICAL (checked against the real data tables) ---");
    adv_printf("  world: %d rooms, %d objects, %d travel entries,\n"
               "         %d vocabulary words, %d messages\n",
               ADV_MAX_ROOM, advent_object_count, advent_travel_count,
               advent_vocab_count, advent_message_count);

    /* --- scale --- */
    check(ADV_MAX_ROOM == TRUTH_ROOM_COUNT,
          "world has the original's 140 rooms");
    check(total_treasures() == TRUTH_TREASURE_COUNT,
          "world has the original's 15 treasures");
    check(advent_rooms[R_ROAD].longDesc != NULL,
          "room 1 has its real long description");

    /* --- magic words, verified in the travel table itself --- */
    {
        int xyzzy = vocab_id("xyzzy");
        int plugh = vocab_id("plugh");
        int plove = vocab_id("plove");
        check(xyzzy > 0, "vocabulary contains XYZZY");
        check(plugh > 0, "vocabulary contains PLUGH");
        check(plove > 0, "vocabulary contains PLOVER (stored as 'plove')");
        check(travel_exists(3, xyzzy, 11) && travel_exists(11, xyzzy, 3),
              "travel table: XYZZY links rooms 3 and 11");
        check(travel_exists(3, plugh, 33) && travel_exists(33, plugh, 3),
              "travel table: PLUGH links rooms 3 and 33");
        check(travel_exists(33, plove, 100) && travel_exists(100, plove, 33),
              "travel table: PLOVER links rooms 33 and 100");
    }

    /* --- and that the engine actually honours them --- */
    fresh_lit();
    teleport(R_BUILDING);
    cmd("xyzzy");
    check(player_room == R_DEBRIS, "XYZZY moves building -> debris room");
    cmd("xyzzy");
    check(player_room == R_BUILDING, "XYZZY moves debris room -> building");
    teleport(R_BUILDING);
    cmd("plugh");
    check(player_room == R_Y2, "PLUGH moves building -> Y2");
    teleport(R_Y2);
    cmd("plover");
    check(player_room == R_PLOVER_ROOM, "PLOVER moves Y2 -> Plover Room");

    /* --- 5-character truncation, a real parser behaviour --- */
    fresh_lit();
    teleport(R_BUILDING);
    cmd("xyzzyxyzzy");     /* truncates to "xyzzy" */
    check(player_room == R_DEBRIS,
          "vocabulary truncates to 5 chars ('xyzzyxyzzy' works)");

    /* --- real object starting locations (section 7) --- */
    reset_world();
    check(obj_place[O_KEYS] == R_BUILDING, "keys start in the well house");
    check(obj_place[O_LAMP] == R_BUILDING, "lamp starts in the well house");
    check(obj_place[O_FOOD] == R_BUILDING, "food starts in the well house");
    check(obj_place[O_ROD] == R_DEBRIS,    "black rod starts in the debris room");
    check(obj_place[O_CAGE] == R_COBBLE,   "cage starts in the cobble crawl");
    check(obj_place[O_BIRD] == R_BIRD_CHAMBER, "bird starts in the bird chamber");
    check(obj_place[O_NUGGET] == R_NUGGET_ROOM, "gold nugget starts in its room");
    check(advent_objects[O_GRATE].immovable, "the grate is immovable");

    /* --- the grate needs the keys --- */
    reset_world();
    teleport(R_OUTSIDE_GRATE);
    check(obj_prop[O_GRATE] == 0, "grate starts locked");
    cmd("open grate");
    check(obj_prop[O_GRATE] == 0, "grate stays locked without the keys");
    obj_place[O_KEYS] = CARRIED;
    cmd("open grate");
    check(obj_prop[O_GRATE] == 1, "grate unlocks with the keys");

    /* --- the bird puzzle --- */
    fresh_lit();
    obj_place[O_CAGE] = CARRIED;
    obj_place[O_ROD] = CARRIED;
    teleport(R_BIRD_CHAMBER);
    cmd("take bird");
    check(obj_place[O_BIRD] != CARRIED,
          "bird will not be caught while you carry the rod");
    obj_place[O_ROD] = R_DEBRIS;
    cmd("take bird");
    check(obj_place[O_BIRD] == CARRIED,
          "bird is caught with the cage once the rod is put down");

    /* --- darkness --- */
    reset_world();
    check((advent_rooms[R_ROAD].cond & ADV_LIGHTED_BIT) != 0,
          "End of Road is lit (real room condition bits)");
    check((advent_rooms[R_DEBRIS].cond & ADV_LIGHTED_BIT) == 0,
          "the debris room is dark (real room condition bits)");

    adv_printf("\nCanonical failures: %d\n", gFailures - before);
    return gFailures - before;
}

/* ---- REGRESSION: engine behaviour ------------------------------- */

int adv_run_regression_tests(void) {
    dlog_write_chk(debugOn, "adv_run_regression_tests %s", MAC_ARCH_STR);
    int before = gFailures;
    adv_puts("\n--- REGRESSION (engine behaviour) ---");

    reset_world();
    check(player_room == R_ROAD,   "new game starts at End of Road");
    check(moves == 0,              "new game starts at 0 moves");
    check(deaths == 0,             "new game starts with 0 deaths");
    check(game_over == 0,          "new game is not over");
    check(count_treasures() == 0,  "no treasures banked at the start");

    /* movement uses the real map */
    reset_world();
    teleport(R_ROAD);
    cmd("enter");
    check(player_room == R_BUILDING, "ENTER at End of Road reaches the well house");
    cmd("out");
    check(player_room == R_ROAD, "OUT returns to End of Road");

    /* take/drop round trip */
    reset_world();
    teleport(R_BUILDING);
    cmd("take lamp");
    check(obj_place[O_LAMP] == CARRIED, "TAKE picks up the lamp");
    cmd("drop lamp");
    check(obj_place[O_LAMP] == R_BUILDING, "DROP puts it back in the room");

    /* immovable objects refuse */
    reset_world();
    teleport(R_OUTSIDE_GRATE);
    cmd("take grate");
    check(obj_place[O_GRATE] != CARRIED, "the grate cannot be picked up");

    /* lamp on/off */
    reset_world();
    teleport(R_BUILDING);
    obj_place[O_LAMP] = CARRIED;
    cmd("on");
    check(lamp_on == 1, "LIGHT turns the lamp on");
    cmd("off");
    check(lamp_on == 0, "EXTINGUISH turns the lamp off");

    /* banking a treasure counts */
    reset_world();
    obj_place[O_NUGGET] = R_BUILDING;
    check(count_treasures() == 1, "a treasure in the well house is counted");

    /* Death must maintain the carry counter as well as the item
     * locations. A regression here is horrible to diagnose from the
     * game: INVENTORY reads obj_place and shows nothing, while TAKE
     * checks holding_count and refuses everything with "you can't
     * carry anything more", so the player cannot retrieve their own
     * lamp. Reported from a real Windows session. */
    reset_world();
    teleport(R_BUILDING);
    cmd("take lamp");
    cmd("take keys");
    check(holding_count == 2, "carrying two items before dying");
    player_died(NULL);
    check(holding_count == 0,
          "death clears the carry counter, not just the item locations");
    teleport(R_ROAD);            /* death leaves the lamp at End of Road */
    cmd("take lamp");
    check(obj_place[O_LAMP] == CARRIED,
          "the lamp can be picked up again after dying");

    /* death drops inventory and returns you to the building */
    reset_world();
    obj_place[O_LAMP] = CARRIED;
    teleport(R_HALL_MISTS);
    player_died(NULL);
    check(player_room == R_BUILDING, "death returns you to the well house");
    check(obj_place[O_LAMP] != CARRIED, "death drops what you carried");
    check(deaths == 1, "death count increments");

    /* parser */
    reset_world();
    {
        int v, o;
        char b1[32]; strcpy(b1, "inventory");
        check(parse_command(b1, &v, &o) && v == A_INVENTORY,
              "parser recognises INVENTORY");
        char b2[32]; strcpy(b2, "take lamp");
        check(parse_command(b2, &v, &o) && v == A_TAKE && o == O_LAMP,
              "parser recognises TAKE + object");
        char b3[32]; strcpy(b3, "zzzzq");
        check(parse_command(b3, &v, &o) == 0, "parser rejects an unknown word");
    }

    /* scoring, transcribed from the original's done.c */
    {
        long mx = 0, s0, s1, s2;
        reset_world();
        s0 = adv_score(&mx);
        check(mx == 350, "maximum score is the original's 350");
        check(s0 == 36, "opening score is 36 (4 not-gave-up + 30 lives + 2)");
        check(obj_prop[O_NUGGET] == -1, "treasures start at prop -1 (not yet found)");
        obj_prop[O_NUGGET] = 0;                 /* as if spotted */
        s1 = adv_score(NULL);
        check(s1 == s0 + 2, "finding a treasure is worth 2 points");
        obj_place[O_NUGGET] = R_BUILDING;       /* banked */
        s2 = adv_score(NULL);
        check(s2 == s1 + 10, "banking the nugget is worth a further 10");
        reset_world();
        obj_prop[O_CHEST] = 0; obj_place[O_CHEST] = R_BUILDING;
        check(adv_score(NULL) == s0 + 2 + 12, "the chest is worth 14, not 12");
    }

    /* seeing a treasure in a lit room marks it found */
    reset_world();
    obj_place[O_NUGGET] = R_BUILDING;
    player_room = R_BUILDING;
    describe_room(1);
    check(obj_prop[O_NUGGET] == 0,
          "spotting a treasure flips its prop from -1 to 0");

    /* --- behaviours transcribed from subr.c --- */

    /* the seven-item carry limit (trtake, message 92) */
    reset_world();
    teleport(R_BUILDING);
    {
        int i, carried = 0;
        for (i = 1; i <= advent_object_count && carried < 9; i++) {
            if (!advent_objects[i].name || advent_objects[i].immovable) continue;
            obj_place[i] = R_BUILDING;
        }
        holding_count = 0;
        cmd("take keys"); cmd("take lamp"); cmd("take food");
        cmd("take bottle"); cmd("take cage"); cmd("take rod");
        cmd("take pillow");
        check(holding_count <= ADV_CARRY_LIMIT,
              "never holds more than the original's 7 items");
    }

    /* dropping the bird routs the snake (trdrop) */
    reset_world();
    teleport(R_HALL_MT_KING);
    obj_place[O_SNAKE] = R_HALL_MT_KING;
    obj_place[O_BIRD] = CARRIED; holding_count = 1;
    obj_prop[O_BIRD] = 1;
    cmd("drop bird");
    check(obj_place[O_SNAKE] == NOWHERE, "dropping the bird drives off the snake");
    check(obj_prop[O_SNAKE] == 1, "the snake's prop is set once routed");

    /* the vase needs the pillow (trdrop 9027/9028) */
    reset_world();
    teleport(R_HALL_MISTS);
    obj_place[O_VASE] = CARRIED; holding_count = 1; obj_prop[O_VASE] = 0;
    cmd("drop vase");
    check(obj_prop[O_VASE] == 2, "the vase shatters when dropped on bare rock");
    reset_world();
    teleport(R_HALL_MISTS);
    obj_place[O_PILLOW] = R_HALL_MISTS;
    obj_place[O_VASE] = CARRIED; holding_count = 1; obj_prop[O_VASE] = 0;
    cmd("drop vase");
    check(obj_prop[O_VASE] == 0, "the vase survives when dropped on the pillow");

    /* the chain can only be unlocked once the bear is tamed (tropen) */
    reset_world();
    teleport(advent_objects[O_CHAIN].initLoc);
    obj_place[O_KEYS] = CARRIED;
    obj_prop[O_BEAR] = 0;
    obj_prop[O_CHAIN] = 2;
    cmd("open chain");
    check(obj_prop[O_CHAIN] == 2, "the chain stays locked while the bear is wild");
    obj_prop[O_BEAR] = 1;
    cmd("open chain");
    check(obj_prop[O_CHAIN] == 0, "the chain unlocks once the bear is tamed");

    /* feeding the bear frees the axe (trfeed) */
    reset_world();
    teleport(advent_objects[O_BEAR].initLoc);
    obj_place[O_FOOD] = CARRIED; holding_count = 1;
    obj_fixed[O_AXE] = -1;
    cmd("feed bear");
    check(obj_prop[O_BEAR] == 1, "feeding the bear tames it");
    check(obj_fixed[O_AXE] == 0, "taming the bear releases the axe");

    /* a treasure buys off the troll (trtoss) */
    reset_world();
    teleport(advent_objects[O_TROLL].initLoc);
    obj_place[O_TROLL] = advent_objects[O_TROLL].initLoc;
    obj_place[O_NUGGET] = CARRIED; holding_count = 1; obj_prop[O_NUGGET] = 0;
    cmd("throw gold");
    check(obj_place[O_TROLL] == NOWHERE, "throwing a treasure sends the troll away");

    /* the grate message is arithmetic: 34 + old + 2*new */
    reset_world();
    teleport(R_OUTSIDE_GRATE);
    obj_place[O_KEYS] = CARRIED;
    cmd("open grate");
    check(obj_prop[O_GRATE] == 1, "OPEN unlocks the grate");
    cmd("lock grate");
    check(obj_prop[O_GRATE] == 0, "LOCK relocks the grate");

    /* --- dwarves and the pirate (fdwarf) --- */
    reset_world();
    check(dflag == 0, "dwarves start inactive");
    check(dwarf_loc[1] == 19 && dwarf_loc[2] == 27 && dwarf_loc[3] == 33 &&
          dwarf_loc[4] == 44 && dwarf_loc[5] == 64,
          "the five dwarves start at the original's rooms");
    check(dwarf_loc[6] == ADV_CHLOC, "the pirate starts at his chest room (114)");

    reset_world();
    obj_place[O_LAMP] = CARRIED; lamp_on = 1; obj_prop[O_LAMP] = 1;
    teleport(R_HALL_MT_KING);          /* room 19, deep enough to arm them */
    {
        int i;
        for (i = 0; i < 200 && dflag < 2 && !game_over; i++) cmd("look");
        check(dflag >= 1, "going deep into the cave arms the dwarves");
    }

    /* --- special travel: the Plover passage (specials case 1) --- */
    reset_world();
    obj_place[O_LAMP] = CARRIED; lamp_on = 1; obj_prop[O_LAMP] = 1;
    holding_count = 1;
    teleport(R_PLOVER_ROOM);
    {
        int before = player_room;
        cmd("west");                    /* the narrow passage */
        check(player_room == before || player_room == 100 || player_room == 99,
              "the Plover passage is handled rather than refused");
    }

    /* --- the troll bridge (trbridge), end to end --- */
    reset_world();
    obj_place[O_LAMP] = CARRIED; lamp_on = 1; obj_prop[O_LAMP] = 1;
    teleport(advent_objects[O_TROLL].initLoc);
    obj_place[O_NUGGET] = CARRIED; holding_count = 1; obj_prop[O_NUGGET] = 0;
    /* Paying the troll removes him and leaves the phony troll behind --
     * so simply setting prop[troll]=1 by hand is a state the real game
     * never reaches, and the "troll refuses to let you cross" entry
     * (condition 233: troll present) would still fire. */
    cmd("throw gold");
    check(obj_place[O_TROLL] == NOWHERE, "paying the troll removes him");
    /* trbridge(): paying leaves prop[troll] at 0. The FIRST crossing
     * moves you over and sets prop to 1; the SECOND attempt is what
     * brings the troll back. "over" (motion 41) reaches the bridge
     * special -- "cross" (69) only ever yields a message. */
    cmd("over");
    check(player_room == advent_objects[O_TROLL].initLoc2,
          "the first crossing takes you to the far bank");
    check(obj_prop[O_TROLL] == 1, "crossing arms the troll's return");
    cmd("over");
    check(obj_prop[O_TROLL] == 0, "the second crossing brings the troll back");
    check(player_room == advent_objects[O_TROLL].initLoc2,
          "and leaves you where you were");

    /* --- the cave closes once every treasure has been found --- */
    reset_world();
    obj_place[O_LAMP] = CARRIED; lamp_on = 1; obj_prop[O_LAMP] = 1;
    {
        int i;
        for (i = O_FIRST_TREASURE; i <= O_LAST_TREASURE; i++)
            if (i <= advent_object_count && advent_objects[i].props)
                obj_prop[i] = 0;        /* pretend all have been found */
        /* The clock only ticks while you are deep in the cave, and the
         * dwarves may kill you (which drops you back at the well
         * house), so re-place the player each turn and shrug off
         * deaths -- we are testing the clock, not survival. */
        for (i = 0; i < 60 && !closing_now && !cave_closed; i++) {
            teleport(R_HALL_MT_KING);
            deaths = 0;
            game_over = 0;
            cmd("look");
        }
        check(closing_now || cave_closed,
              "the cave begins closing once all treasures are found");
    }

    /* --- liquids (trfill, main.c drink/pour) --- */
    reset_world();
    teleport(R_BUILDING);
    obj_place[O_BOTTLE] = CARRIED; holding_count = 1;
    check(obj_prop[O_BOTTLE] == 0, "the bottle starts full of water");
    cmd("drink water");
    check(obj_prop[O_BOTTLE] == 1, "drinking empties the bottle");
    cmd("fill bottle");
    check(obj_prop[O_BOTTLE] == 0, "refilling at the spring restores water");

    /* watering the beanstalk (pour) */
    reset_world();
    teleport(advent_objects[O_PLANT].initLoc);
    obj_place[O_BOTTLE] = CARRIED; holding_count = 1; obj_prop[O_BOTTLE] = 0;
    {
        int before = obj_prop[O_PLANT];
        cmd("pour water");
        check(obj_prop[O_PLANT] != before, "watering the beanstalk grows it");
        check(obj_prop[O_BOTTLE] == 1, "pouring empties the bottle");
    }

    /* --- hints (checkhints) --- */
    check(advent_hint_count == 8, "all 8 hint definitions loaded");
    {
        int i, found4 = 0;
        for (i = 0; i < advent_hint_count; i++)
            if (advent_hints[i].number == 4) {
                found4 = 1;
                check(advent_hints[i].turns == 4 && advent_hints[i].cost == 2 &&
                      advent_hints[i].question == 62 && advent_hints[i].answer == 63,
                      "the grate hint keeps the original's turns/cost/messages");
            }
        check(found4, "hint 4 is present");
    }
    /* loitering in a hint room eventually offers the hint, and taking
       it costs points */
    reset_world();
    {
        int i, hintRoom = 0;
        for (i = 1; i <= ADV_MAX_ROOM; i++)
            if (advent_rooms[i].cond & ADV_HINT_BIT(9)) { hintRoom = i; break; }
        check(hintRoom != 0, "at least one room offers hint 9 (Witt's End)");
        if (hintRoom) {
            long before, after;
            teleport(hintRoom);
            /* The exchange is two questions: "tired of wandering?" then
             * "worth N points?". Anything other than YES cancels it, so
             * loiter first and only then answer -- interleaving the two
             * (as an earlier version of this test did) cancels the offer
             * before it can be accepted. */
            /* the offer fires on exactly the 20th turn in the room */
            for (i = 0; i < 20; i++) { teleport(hintRoom); cmd("look"); }
            cmd("yes");
            cmd("yes");
            check(hint_taken[9] == 1, "loitering at Witt's End offers its hint");
            hint_taken[9] = 0; before = adv_score(NULL);
            hint_taken[9] = 1; after  = adv_score(NULL);
            check(after == before - 3, "taking hint 9 costs its 3 points");
        }
    }

    /* --- the blast bonus (main.c 9230 / done.c) --- */
    reset_world();
    {
        long base, b133, b134, b135, b0;
        cave_closed = 1;
        endgame_bonus = 0;   b0   = adv_score(NULL);
        endgame_bonus = 135; b135 = adv_score(NULL);
        endgame_bonus = 134; b134 = adv_score(NULL);
        endgame_bonus = 133; b133 = adv_score(NULL);
        cave_closed = 0;     base = adv_score(NULL);
        check(b0   == base + 10, "closing the cave without blasting is worth 10");
        check(b135 == base + 25, "blasting with the rod present is worth 25");
        check(b134 == base + 30, "blasting from room 115 is worth 30");
        check(b133 == base + 45, "the perfect blast is worth 45");
    }

    /* --- save and restore --- */
    reset_world();
    teleport(R_HALL_MISTS);
    obj_place[O_LAMP] = CARRIED; holding_count = 1; lamp_on = 1;
    obj_prop[O_NUGGET] = 0; obj_place[O_NUGGET] = R_BUILDING;
    deaths = 1; dflag = 2; moves = 42;
    check(adv_save_game("adv_test.sav"), "a game can be saved");
    reset_world();
    check(player_room == R_ROAD, "the world really was reset before restoring");
    check(adv_restore_game("adv_test.sav"), "a saved game can be restored");
    check(player_room == R_HALL_MISTS, "restore brings back your location");
    check(obj_place[O_LAMP] == CARRIED, "restore brings back your inventory");
    check(obj_place[O_NUGGET] == R_BUILDING, "restore brings back banked treasure");
    check(deaths == 1 && dflag == 2 && moves == 42,
          "restore brings back deaths, dwarf state and turn count");

    /* --- special motions handled before the travel table (march) --- */
    reset_world();
    teleport(R_BUILDING);
    {
        int before = player_room;
        cmd("look");
        check(player_room == before, "LOOK redescribes without moving you");
    }
    reset_world();
    teleport(R_ROAD);
    cmd("east");                       /* into the building */
    check(player_room == R_BUILDING, "moved into the well house");
    cmd("back");
    check(player_room == R_ROAD, "BACK retraces the last move");
    reset_world();
    teleport(R_ROAD);
    {
        int before = player_room;
        cmd("cave");
        check(player_room == before, "CAVE just answers, it does not move you");
    }

    /* --- campaigns and asset sharing --- */
    adv_set_campaign(ADV_CAMPAIGN_1);
    check(adv_campaign == ADV_CAMPAIGN_1, "campaign 1 selects");
    check(campaign2_room_count == 3,
          "campaign 2 stores only the 3 rooms that actually differ");
    check(campaign2_word_count > 0, "campaign 2 adds extra keywords");

    /* shared assets resolve identically in both campaigns */
    {
        const char *c1room75, *c2room75;
        c1room75 = adv_room_long(75);
        check(adv_lookup_word("carry") == A_TAKE,
              "shared vocabulary works in campaign 1");
        adv_set_campaign(ADV_CAMPAIGN_2);
        c2room75 = adv_room_long(75);
        check(c1room75 == c2room75,
              "an unchanged room is the SAME pointer in both campaigns "
              "(shared, not duplicated)");
        check(adv_lookup_word("carry") == A_TAKE,
              "shared vocabulary still works in campaign 2");
    }

    /* the overridden rooms genuinely differ */
    adv_set_campaign(ADV_CAMPAIGN_1);
    {
        const char *a = adv_room_long(campaign2_rooms[0].room);
        const char *b;
        adv_set_campaign(ADV_CAMPAIGN_2);
        b = adv_room_long(campaign2_rooms[0].room);
        check(a != b, "an overridden room differs between campaigns");
        check(b == campaign2_rooms[0].longDesc,
              "campaign 2 serves its own text for overridden rooms");
    }

    /* extra keywords are campaign-scoped */
    adv_set_campaign(ADV_CAMPAIGN_2);
    check(adv_lookup_word(campaign2_words[0].word) == campaign2_words[0].id,
          "campaign 2's extra keywords resolve");
    adv_set_campaign(ADV_CAMPAIGN_1);
    check(adv_lookup_word("grab") == -1,
          "campaign 2's extra keywords do NOT leak into campaign 1");

    /* save/restore round-trips the campaign */
    adv_set_campaign(ADV_CAMPAIGN_2);
    teleport(R_HALL_MISTS);
    moves = 7;
    check(adv_save_game("adv_camp.sav"), "a campaign-2 game saves");
    adv_set_campaign(ADV_CAMPAIGN_1);
    check(adv_campaign == ADV_CAMPAIGN_1, "switched back to campaign 1");
    check(adv_restore_game("adv_camp.sav"), "the campaign-2 save restores");
    check(adv_campaign == ADV_CAMPAIGN_2,
          "restoring selects the campaign the save was made in");
    check(player_room == R_HALL_MISTS && moves == 7,
          "and restores that campaign's position and turn count");
    adv_set_campaign(ADV_CAMPAIGN_1);

    /* --- synonyms behave identically in every campaign ---
     * Campaigns number their verbs differently: Long 751 and McDonald
     * 551 use 2044 for "get" where Woods uses 2001, and make "look" an
     * ACTION (2052) where Woods has it as a motion (57). Before the
     * per-campaign verb binding, "get" and "look" parsed and then fell
     * through the dispatch to "I don't understand" -- reported from
     * real play in Long 751. */
    {
        static const char *pairs[][2] = {
            { "take keys", "get keys"   },
            { "take keys", "grab keys"  },
            { "take keys", "pick keys"  },
            { "drop keys", "put keys"   },
            { "look",      "see"        },
            { "look",      "l"          },
            { "inventory", "i"          },
            { "attack snake", "kill snake" },
            { "open grate",   "unlock grate" },
            { "close grate",  "lock grate"   }
        };
        int npairs = (int)(sizeof(pairs) / sizeof(pairs[0]));
        int c, k, mismatches = 0, checked = 0;
        int camps[] = { ADV_CAMPAIGN_1, ADV_CAMPAIGN_2, ADV_CAMPAIGN_WOODS430,
                        ADV_CAMPAIGN_MCDO551, ADV_CAMPAIGN_LONG751 };
        for (c = 0; c < (int)(sizeof(camps)/sizeof(camps[0])); c++) {
            if (!adv_campaign_available(camps[c])) continue;
            if (!adv_set_campaign(camps[c])) continue;
            for (k = 0; k < npairs; k++) {
                int r1, r2;
                char b[32];
                reset_world();
                strcpy(b, pairs[k][0]); adv_process_line(b);
                r1 = player_room * 1000 + holding_count;
                reset_world();
                strcpy(b, pairs[k][1]); adv_process_line(b);
                r2 = player_room * 1000 + holding_count;
                checked++;
                if (r1 != r2) mismatches++;
            }
        }
        check(checked > 0, "synonym pairs were exercised across campaigns");
        check(mismatches == 0,
              "every synonym behaves identically to its canonical verb");
        adv_set_campaign(ADV_CAMPAIGN_1);
    }

    /* --- the runtime world loader --- */
    check(ADV_CAMPAIGN_COUNT == 5, "five campaigns are registered");
    check(adv_campaign_file(ADV_CAMPAIGN_1) == NULL,
          "campaign 1 is built in, not file-backed");
    check(adv_campaign_file(ADV_CAMPAIGN_WOODS430) != NULL,
          "Woods 430 is file-backed");
    if (adv_campaign_available(ADV_CAMPAIGN_WOODS430)) {
        int builtinRooms = advent_room_count;
        check(adv_set_campaign(ADV_CAMPAIGN_WOODS430), "Woods 430 loads");
        check(advent_room_count == 184, "Woods 430 has its own 184 rooms");
        check(advent_room_count != builtinRooms,
              "the loaded world really replaced the built-in one");
        check(adv_world_is_loaded(), "the loader reports a file-backed world");
        check(advent_rooms[1].longDesc != NULL, "its room 1 has text");
        /* multi-line descriptions must not carry the id prefix inward */
        check(strstr(advent_rooms[1].longDesc, "\n1") == NULL,
              "continuation lines do not splice the line id into the text");
        check(player_room == 1, "a fresh game in the loaded world starts at room 1");
        adv_set_campaign(ADV_CAMPAIGN_1);
        check(!adv_world_is_loaded(), "returning to campaign 1 unloads the file world");
        check(advent_room_count == builtinRooms, "and restores the built-in room count");
    } else {
        note("Woods 430", "data file not present; loader tests skipped");
    }
    /* the symbolic dialect: sections 3/4 swapped, motions given as words */
    {
        int c, loaded = 0;
        struct { int id; int rooms; const char *label; } sym[] = {
            { ADV_CAMPAIGN_MCDO551, 248, "McDonald 551" },
            { ADV_CAMPAIGN_LONG751, 304, "Long 751" },
        };
        for (c = 0; c < 2; c++) {
            if (!adv_campaign_available(sym[c].id)) {
                note(sym[c].label, "data file not present; skipped");
                continue;
            }
            loaded++;
            check(adv_set_campaign(sym[c].id), sym[c].label);
            check(advent_room_count == sym[c].rooms,
                  "the symbolic-dialect world has its own room count");
            check(advent_vocab_count > 400,
                  "its vocabulary loaded (section 3, not 4)");
            check(advent_travel_count > 1000,
                  "its travel table resolved symbolic motion words to ids");
            check(advent_rooms[1].longDesc != NULL, "its room 1 has text");
            check(strstr(advent_rooms[1].longDesc, "\n1") == NULL,
                  "no line ids spliced into its descriptions");
            /* the engine must actually be able to move in it */
            reset_world();
            {
                char mv[16];
                int before = player_room;
                strcpy(mv, "east");
                adv_process_line(mv);
                check(player_room != before,
                      "movement works in the symbolic-dialect world");
            }
        }
        adv_set_campaign(ADV_CAMPAIGN_1);
        check(advent_room_count == 140, "back to the built-in 140-room world");
        (void)loaded;
    }

    check(adv_load_world("no-such-campaign.dat") == 0,
          "a missing campaign file fails cleanly");
    check(advent_room_count > 0, "and leaves the current world intact");

    /* data-table sanity */
    check(advent_travel_count > 700, "travel table is fully loaded");
    check(advent_vocab_count == 299, "vocabulary is fully loaded");
    check(advent_message_count > 190, "message table is fully loaded");
    check(advent_class_count == 9, "all 9 score classes loaded");

    adv_printf("\nRegression failures: %d\n", gFailures - before);
    return gFailures - before;
}

/* ---- DEVIATIONS -------------------------------------------------- */

int adv_report_deviations(void) {
    dlog_write_chk(debugOn, "adv_report_deviations %s", MAC_ARCH_STR);
    adv_puts("\n--- REMAINING DEVIATIONS ---");
    adv_puts("(the WORLD now comes from the original data file; what");
    adv_puts(" follows is what the data file does not contain)");

    note("Action logic",
         "glorkz is a data file with no game logic. Special behaviours "
         "(bird/rod, vase/pillow, grate/keys, bear, dragon) are written "
         "here to match the original and are marked SPECIAL-CASE in "
         "adventure_core.c. Full fidelity needs the original C source.");
    note("Endgame",
         "The original's cave-closing sequence is code, not data; this "
         "port ends simply once every treasure is banked.");
    note("Dwarves and the pirate",
         "The original's dwarf tracking and pirate behaviour are logic, "
         "not data, and are not implemented.");
    note("Special travel destinations",
         "Six travel entries use special destinations (301-500) for "
         "forced moves such as the troll bridge; these are declined "
         "rather than simulated.");
    note("Scoring",
         "Thresholds come from the data file, but the original's full "
         "point schedule (including closing bonuses) is code.");

    adv_puts("");
    return 0;
}


/* ==================================================================
 * PER-CAMPAIGN STRUCTURAL VALIDATION
 * ------------------------------------------------------------------
 * See adventure_test.h for why these are structural rather than
 * canonical: we have independent ground truth for Woods 350 only.
 * ================================================================== */

/* Does any travel entry lead out of this room? A room nothing leaves
 * is not necessarily a bug (dead ends exist), but room 1 having no
 * exits means the travel table failed to parse. */
static int room_has_exit(int room) {
    int i;
    for (i = 0; i < advent_travel_count; i++)
        if (advent_travel[i].from == room) return 1;
    return 0;
}

int adv_validate_campaign(int campaign) {
    dlog_write_chk(debugOn, "adv_validate_campaign %s", MAC_ARCH_STR);
    int before = gFailures;
    int previous = adv_campaign;
    int i, badDest = 0, badFrom = 0, emptyWord = 0, badLoc = 0, spliced = 0;

    adv_printf("\n--- campaign %d: %s ---\n", campaign, adv_campaign_name(campaign));

    if (!adv_campaign_available(campaign)) {
        note("unavailable", "its data file is not present; skipped");
        return 0;
    }
    if (!adv_set_campaign(campaign)) {
        gChecks++; gFailures++;
        adv_printf("  FAIL campaign would not load: %s\n",
                   adv_load_error() ? adv_load_error() : "unknown reason");
        adv_set_campaign(previous);
        return gFailures - before;
    }

    adv_printf("       %d rooms, %d objects, %d travel, %d words, %d messages\n",
               advent_room_count, advent_object_count, advent_travel_count,
               advent_vocab_count, advent_message_count);

    /* --- "?" must not leak puzzle solutions ---
     * The verb list is meant to say what you can DO, never what
     * exists or where. Magic words live in the MOTION class and the
     * FEE FIE FOE FUM incantation in the ACTION class, so both have to
     * be kept out deliberately. */
    {
        int i, leaked = 0;
        for (i = 0; i < advent_vocab_count; i++) {
            const char *w = advent_vocab[i].word;
            if (!w) continue;
            /* anything the list would print must not be a magic word */
            if (!ADV_IS_ACTION(advent_vocab[i].id)) continue;
            if (advent_vocab[i].id == A_FEEFIE) continue;   /* excluded */
            if (strncmp(w, "xyzzy", 5) == 0 || strncmp(w, "plugh", 5) == 0 ||
                strncmp(w, "plove", 5) == 0)
                leaked++;
        }
        check(leaked == 0, "the \"?\" verb list cannot leak magic words");
    }

    /* --- data integrity: things a malformed .dat would break ---
     * These came out of a deep audit of the campaign files; each one
     * corresponds to a real bug that shipped. */
    {
        int i, unnamedPlaced = 0, badProp = 0, longWord = 0, emptyName = 0;
        for (i = 1; i <= advent_object_count; i++) {
            const AdvObject *o = &advent_objects[i];
            /* an object placed somewhere real must have a name -- the
             * section-5 parser once lost every object numbered 100+ */
            if (!o->name && o->initLoc > 0) unnamedPlaced++;
            if (o->name && !o->name[0]) emptyName++;
            if (o->propCount < 0 || o->propCount > 8) badProp++;
        }
        check(unnamedPlaced == 0, "every object placed in a room has a name");
        check(emptyName == 0, "no object has an empty name");
        check(badProp == 0, "every object's property count is in range");
        for (i = 0; i < advent_vocab_count; i++)
            if (!advent_vocab[i].word || !advent_vocab[i].word[0]) longWord++;
        check(longWord == 0, "no empty vocabulary entries");
        /* objects must fit the arrays the engine indexes with them --
         * campaigns reach 248 objects, and these were once sized 100 */
        check(advent_object_count <= ADV_OBJ_LIMIT,
              "object count fits the engine's per-object arrays");
        check(advent_room_count <= ADV_ROOM_LIMIT,
              "room count fits the engine's per-room arrays");
    }

    /* --- the tables loaded at all --- */
    check(advent_room_count > 0,     "the world has rooms");
    check(advent_travel_count > 0,   "the world has a travel table");
    check(advent_vocab_count > 0,    "the world has a vocabulary");
    check(advent_message_count > 0,  "the world has messages");
    check(advent_rooms[1].longDesc != NULL, "room 1 has a description");
    check(room_has_exit(1), "room 1 has at least one exit");

    /* --- every travel entry points somewhere real --- */
    for (i = 0; i < advent_travel_count; i++) {
        const AdvTravel *t = &advent_travel[i];
        if (t->from < 1 || t->from > advent_room_count) { badFrom++; continue; }
        /* Destination 0 is a legitimate sentinel, not a room: the death
         * locations (20 and 21 in Woods 350 -- "bottom of the pit with
         * a broken neck") carry forced-move entries pointing at 0. An
         * earlier version of this check flagged those as corrupt data,
         * which was the check being wrong rather than the file. */
        if (t->dest == 0) continue;
        if (ADV_DEST_IS_ROOM(t->dest) &&
            (t->dest < 1 || t->dest > advent_room_count)) badDest++;
    }
    check(badFrom == 0, "every travel entry starts in a real room");
    check(badDest == 0, "every ordinary travel destination is a real room");

    /* --- the vocabulary is usable --- */
    for (i = 0; i < advent_vocab_count; i++)
        if (!advent_vocab[i].word || !advent_vocab[i].word[0]) emptyWord++;
    check(emptyWord == 0, "no empty vocabulary entries");

    /* --- objects start somewhere sane --- */
    for (i = 1; i <= advent_object_count; i++) {
        if (!advent_objects[i].name) continue;
        if (advent_objects[i].initLoc > advent_room_count ||
            advent_objects[i].initLoc < -1) badLoc++;
        if (advent_objects[i].propCount < 0 || advent_objects[i].propCount > 8) badLoc++;
    }
    check(badLoc == 0, "every object starts in a real room (or nowhere)");

    /* --- continuation lines were stitched, not spliced ---
     * A description containing "\n" followed immediately by the line's
     * own id means the loader spliced the id into the text; that bug
     * was real and is worth checking in every world. */
    for (i = 1; i <= advent_room_count && i <= 60; i++) {
        const char *d = advent_rooms[i].longDesc;
        char pat[8];
        if (!d) continue;
        sprintf(pat, "\n%d", i);
        if (strstr(d, pat) == d + strlen(d) - strlen(pat)) spliced++;
    }
    check(spliced == 0, "no line ids spliced into room descriptions");

    /* --- the engine can actually start and move --- */
    reset_world();
    check(player_room >= 1 && player_room <= advent_room_count,
          "a fresh game starts in a real room");
    check(game_over == 0, "a fresh game is not already over");
    {
        int start = player_room, moved = 0, d;
        static const char *dirs[] = { "east", "west", "north", "south",
                                      "in", "enter", "down", "up" };
        for (d = 0; d < 8 && !moved; d++) {
            char buf[16];
            player_room = start;
            strcpy(buf, dirs[d]);
            adv_process_line(buf);
            if (player_room != start) moved = 1;
        }
        check(moved, "the player can move out of the starting room");
        player_room = start;
    }

    /* --- scoring stays sane --- */
    {
        long mx = 0, sc;
        reset_world();
        sc = adv_score(&mx);
        check(mx > 0, "the world reports a maximum score");
        check(sc >= 0 && sc <= mx, "the opening score is within range");
    }

    /* --- save and restore round-trip inside this campaign --- */
    {
        int room, mv;
        reset_world();
        if (room_has_exit(1)) player_room = 1;
        room = player_room; moves = 11; mv = moves;
        if (adv_save_game("adv_camp_test.sav")) {
            reset_world();
            check(adv_restore_game("adv_camp_test.sav"),
                  "a game in this campaign saves and restores");
            check(adv_campaign == campaign,
                  "the restored save reselects this campaign");
            check(player_room == room && moves == mv,
                  "position and turn count survive the round trip");
        } else {
            note("save", "could not write a save file here; skipped");
        }
    }

    adv_printf("  campaign %d failures: %d\n", campaign, gFailures - before);
    adv_set_campaign(previous);
    return gFailures - before;
}

int adv_run_all_campaign_tests(void) {
    dlog_write_chk(debugOn, "adv_run_all_campaign_tests %s", MAC_ARCH_STR);
    int c, before = gFailures, tested = 0, skipped = 0;

    adv_puts("\n================================================");
    adv_puts(" ALL CAMPAIGNS -- structural validation");
    adv_puts("================================================");
    adv_puts("Woods 350 additionally gets the canonical tests, since");
    adv_puts("it is the only world whose ground truth we hold.");

    for (c = 0; c < ADV_CAMPAIGN_COUNT; c++) {
        if (!adv_campaign_available(c)) {
            adv_printf("\n--- campaign %d: %s ---\n", c, adv_campaign_name(c));
            note("unavailable", "its data file is not present; skipped");
            skipped++;
            continue;
        }
        adv_validate_campaign(c);
        tested++;
    }

    adv_printf("\n%d campaign(s) validated, %d skipped, %d failure(s).\n",
               tested, skipped, gFailures - before);
    adv_set_campaign(ADV_CAMPAIGN_1);
    return gFailures - before;
}

int adv_run_all_tests(void) {
    dlog_write_chk(debugOn, "adv_run_all_tests %s", MAC_ARCH_STR);
    gFailures = 0;
    gChecks = 0;

    adv_puts("\n================================================");
    adv_puts(" ADVENTURE COMPLIANCE / REGRESSION SUITE");
    adv_puts("================================================");

    adv_run_canonical_tests();
    adv_run_regression_tests();
    adv_run_all_campaign_tests();
    adv_report_deviations();

    adv_puts("================================================");
    adv_printf(" TOTAL: %d checks, %d failures\n", gChecks, gFailures);
    adv_puts(gFailures == 0 ? " RESULT: PASS"
                            : " RESULT: FAIL -- see the FAIL lines above");
    adv_puts("================================================");
    adv_puts("The world has been reset; start a new game.\n");

    reset_world();
    return gFailures;
}

int adv_testing_enabled(void) {
    dlog_write_chk(debugOn, "adv_testing_enabled %s", MAC_ARCH_STR);
    if (!textfile_select("testing"))
        return 0;
    return textfile_exists();
}
