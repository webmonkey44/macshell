/*
 * adventure_core.c -- Colossal Cave engine driven by the real 350-point
 * data tables (advent_data.[ch], generated from tools/reference/glorkz).
 *
 * See adventure_core.h for the important distinction between what comes
 * from the data file (the entire world: rooms, travel, objects,
 * vocabulary, messages, scoring -- all exact) and what does not (action
 * logic, which glorkz simply doesn't contain and which is marked
 * SPECIAL-CASE LOGIC below).
 */

#include "adventure_core.h"
#include "textfile.h"
#include "advent_campaign.h"

int debugOn = 1;

int player_room, old_room;
int game_over, score, moves, deaths;
int lamp_on, lamp_turns, dark_warned, turns_underground;

int obj_place[ADV_OBJ_LIMIT + 1];
int obj_place2[ADV_OBJ_LIMIT + 1];
int obj_prop[ADV_OBJ_LIMIT + 1];
int obj_fixed[ADV_OBJ_LIMIT + 1];
int holding_count;
static int pending_dragon;   /* awaiting the yes/no in trkill() */
int dwarf_loc[ADV_NDWARVES + 1];
int dwarf_oldloc[ADV_NDWARVES + 1];
int dwarf_seen[ADV_NDWARVES + 1];
int dflag, dkill, closing_now, cave_closed;
int hint_taken[ADV_MAX_HINT + 1];
int hint_timer[ADV_MAX_HINT + 1];
int endgame_bonus;
/* checkhints() asks two questions in a row; this engine is fed one
 * line at a time, so the exchange is carried across turns. */
static int pending_hint;      /* hint number awaiting an answer */
static int pending_hint_stage;/* 1 = "want a hint?", 2 = "worth N points?" */
static const AdvHint *find_hint(int number);   /* defined below */
static int hint_answer(const char *line);       /* defined below */
static int clock1, clock2;

static int visited[ADV_ROOM_LIMIT + 1];   /* sized for the largest loadable campaign */

/* ------------------------------------------------------------------ */
/* Messages                                                            */
/* ------------------------------------------------------------------ */
/* Emits stored text, turning Long 751 / McDonald 551's ">$<" paragraph
 * separator into the blank line it stands for. Doing this at output
 * time rather than scrubbing the loaded buffer is deliberate: editing
 * the buffer made separator lines look like section headers to the
 * parser and silently truncated the world. */
static void emit_text(const char *s) {
    char buf[2048];
    char *line, *next;
    if (!s) return;
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    line = buf;
    for (;;) {
        next = strchr(line, '\n');
        if (next) *next = '\0';
        {   /* a line that is only the separator becomes a blank line */
            char *t = line;
            while (*t == ' ' || *t == '\t') t++;
            if (strcmp(t, ">$<") == 0) adv_puts("");
            else adv_puts(line);
        }
        if (!next) break;
        line = next + 1;
    }
}

void adv_message(int num) {
    dlog_write_chk(debugOn, "adv_message %s", MAC_ARCH_STR);
    if (num > 0 && num < advent_message_count && advent_messages[num])
        emit_text(advent_messages[num]);
}

/* ------------------------------------------------------------------ */
/* Object helpers                                                      */
/* ------------------------------------------------------------------ */
int object_here(int obj) {
    if (obj < 1 || obj > advent_object_count) return 0;
    return obj_place[obj] == CARRIED ||
           obj_place[obj] == player_room ||
           obj_place2[obj] == player_room;
}

static int obj_at(int obj) {   /* the original's at(): present but not carried */
    if (obj < 1 || obj > advent_object_count) return 0;
    return obj_place[obj] == player_room || obj_place2[obj] == player_room;
}

static void obj_move(int obj, int where) {
    if (obj < 1 || obj > advent_object_count) return;
    if (obj_place[obj] == CARRIED && where != CARRIED) holding_count--;
    if (obj_place[obj] != CARRIED && where == CARRIED) holding_count++;
    obj_place[obj] = where;
}

static void obj_destroy(int obj) { obj_move(obj, NOWHERE); }

static int carrying(int obj) {
    return obj >= 1 && obj <= advent_object_count && obj_place[obj] == CARRIED;
}

static int is_treasure(int obj) {
    return obj >= O_FIRST_TREASURE && obj <= O_LAST_TREASURE;
}

/* The property-state text the data file supplies for an object's
 * current prop value; NULL if that state has no description (which is
 * how the original hides objects that shouldn't be listed). */
static const char *obj_state_text(int obj) {
    const AdvObject *o = &advent_objects[obj];
    int p = obj_prop[obj];
    if (!o->props || p < 0 || p >= o->propCount) return NULL;
    return o->props[p];
}

int total_treasures(void) {
    int i, n = 0;
    for (i = O_FIRST_TREASURE; i <= O_LAST_TREASURE; i++)
        if (i <= advent_object_count && advent_objects[i].name) n++;
    return n;
}

int count_treasures(void) {
    int i, n = 0;
    for (i = O_FIRST_TREASURE; i <= O_LAST_TREASURE; i++)
        if (i <= advent_object_count && obj_place[i] == R_BUILDING) n++;
    return n;
}

/* ------------------------------------------------------------------ */
/* Room description                                                    */
/* ------------------------------------------------------------------ */
static int room_is_lit(void) {
    if (player_room < 1 || player_room > ADV_MAX_ROOM) return 1;
    if (advent_rooms[player_room].cond & ADV_LIGHTED_BIT) return 1;
    /* the lamp lights the room if it is here and switched on */
    return lamp_on && (obj_place[O_LAMP] == CARRIED ||
                       obj_place[O_LAMP] == player_room);
}

void describe_room(int verbose) {
    dlog_write_chk(debugOn, "describe_room %s", MAC_ARCH_STR);
    int i;
    const AdvRoom *r;

    if (player_room < 1 || player_room > ADV_MAX_ROOM) return;
    r = &advent_rooms[player_room];

    if (!room_is_lit()) {
        /* main loop handles the warning + consequence */
        return;
    }

    if (!visited[player_room]) verbose = 1;
    visited[player_room] = 1;

    {   /* text comes from the active campaign, which may override it */
        const char *lng = adv_room_long(player_room);
        const char *sht = adv_room_short(player_room);
        adv_puts("");
        if (verbose && lng)      emit_text(lng);
        else if (sht)            emit_text(sht);
        else if (lng)            emit_text(lng);
    }

    /* List objects present, using the real per-state descriptions. */
    for (i = 1; i <= advent_object_count; i++) {
        if (!advent_objects[i].name) continue;
        if (obj_place[i] == player_room || obj_place2[i] == player_room) {
            const char *t;
            /* Spotting a treasure for the first time flips prop from
             * -1 to 0 (1 for the rug and chain, which start in their
             * "in use" state) -- main.c's room-listing loop. */
            if (obj_prop[i] < 0) {
                obj_prop[i] = (i == O_RUG || i == O_CHAIN) ? 1 : 0;
            }
            t = obj_state_text(i);
            if (t && t[0]) emit_text(t);
        }
    }
}


/* ==================================================================
 * VERB BINDING -- resolve verbs against the ACTIVE campaign
 * ------------------------------------------------------------------
 * The action-word ids in advent_data.h come from the built-in Woods
 * 350 vocabulary, and they are NOT universal. The symbolic-dialect
 * campaigns number their verbs completely differently:
 *
 *      word      Woods 350/430   Long 751 / McDonald 551
 *      get       2001            2044
 *      unlock    2004            2050
 *      lock      2006            2049
 *      look      57 (a MOTION)   2052 (an ACTION)
 *      light     2007            1002  -- the lamp OBJECT, not a verb
 *
 * So "get" and "look" parsed correctly in Long 751 and then fell
 * straight through the dispatch to "I don't understand". This binds
 * each semantic action to whatever id the active campaign actually
 * uses, and translates it back to the canonical id before dispatch, so
 * the rest of the engine is unchanged.
 *
 * Two safety rules:
 *   - a candidate is only accepted if its id is in the right CLASS
 *     (2000..2999 for verbs), which is what stops "light" binding to
 *     the lamp object in Long 751;
 *   - the extra synonyms below are only ever consulted when the word
 *     is NOT already in the campaign's own vocabulary, so a campaign
 *     that gives a word its own meaning always wins.
 * ================================================================== */

typedef struct {
    const char *words;    /* '|'-separated candidates, best first */
    int         canonical;/* the id the engine's dispatch expects */
} VerbSemantic;

/* Candidate lists include both the words a campaign might use and the
 * convenience synonyms a player would reasonably try. All are given in
 * the 5-character truncated form the vocabulary stores. */
static const VerbSemantic kSemantics[] = {
    { "carry|take|get|grab|pick|snatc",       A_TAKE      },
    { "drop|put|stash|relea|place",           A_DROP      },
    { "unloc|open",                           A_OPEN      },
    { "lock|close|shut",                      A_CLOSE     },
    { "light|on|lamp o",                      A_ON        },
    { "extin|off|douse|snuff",                A_OFF       },
    { "inven|i|inv|invnt",                    A_INVENTORY },
    { "attac|kill|hit|fight|slay|stab",       A_KILL      },
    { "throw|toss|hurl|chuck",                A_THROW     },
    { "eat|consu|devou",                      A_EAT       },
    { "drink|sip|quaff",                      A_DRINK     },
    { "fill",                                 A_FILL      },
    { "feed",                                 A_FEED      },
    { "read|peruse",                          A_READ      },
    { "wave|brand|shake",                     A_WAVE      },
    { "score",                                A_SCORE     },
    { "quit",                                 A_QUIT      },
    { "brief|look|l|see|exami|descr|surve",   A_BRIEF     },
    { "break|smash|shatt",                    A_BREAK     },
    { "wake|distu|rouse",                     A_WAKE      },
    { "pour|empty|spill",                     A_POUR      },
    { "find|locat|where|seek",                A_FIND      },
    { "nothi|wait",                           A_NOTHING   },
    { "blast|deton|explo",                    A_BLAST     },
    { "say|chant|speak|utter",                A_SAY       },
    { "calm|tame|placa|pacif",                A_CALM      },
    { "feefi",                                A_FEEFIE    },
    { "rub|polis|touch",                      A_RUB       }
};
#define N_SEMANTICS ((int)(sizeof(kSemantics)/sizeof(kSemantics[0])))

/* campaign id -> canonical id.
 * Sized generously because ONE semantic can have SEVERAL ids in a
 * single campaign: Long 751 has both "carry" (2001) and "get" (2044)
 * meaning take. Mapping only the first match left "get" unhandled,
 * which is exactly the reported symptom. */
#define MAX_VERB_MAP (N_SEMANTICS * 8)
static short gVerbFrom[MAX_VERB_MAP];
static short gVerbTo[MAX_VERB_MAP];
static int   gVerbMapCount;

/* Special motions, resolved per campaign (-1 when the campaign has no
 * such word). LOOK is kept separately because some campaigns make it a
 * motion and others an action. */
static int gm_null, gm_back, gm_look, gm_cave;

/* Raw vocabulary lookup with no aliasing -- used during binding. */
static int vocab_raw(const char *w) {
    int i;
    for (i = 0; i < advent_vocab_count; i++)
        if (strcmp(advent_vocab[i].word, w) == 0)
            return advent_vocab[i].id;
    return -1;
}

/* Walks a '|'-separated candidate list, returning the first id that
 * exists in this campaign AND is in the required class. */
static int resolve_first(const char *words, int wantAction) {
    char buf[16];
    const char *p = words;
    while (*p) {
        int n = 0;
        while (*p && *p != '|' && n < 15) buf[n++] = *p++;
        buf[n] = '\0';
        while (*p == '|') p++;
        if (n) {
            int id = vocab_raw(buf);
            if (id >= 0) {
                if (wantAction) {
                    if (ADV_IS_ACTION(id)) return id;
                } else {
                    if (ADV_IS_MOTION(id)) return id;
                }
            }
        }
    }
    return -1;
}

/* Records every id this campaign uses for a semantic, not just the
 * first, since synonyms frequently carry distinct ids. */
static void map_all(const char *words, int canonical) {
    const char *p = words;
    char buf[16];
    while (*p) {
        int n = 0, id, j, dup = 0;
        while (*p && *p != '|' && n < 15) buf[n++] = *p++;
        buf[n] = '\0';
        while (*p == '|') p++;
        if (!n) continue;
        id = vocab_raw(buf);
        if (id < 0 || !ADV_IS_ACTION(id)) continue;
        if (id == canonical) continue;          /* already correct */
        /* Never remap an id that is itself some semantic's canonical
         * value -- the dispatch already handles it directly, and
         * stealing it breaks that verb. Long 751 gives READ and
         * EXAMINE the same id (2027, which is A_READ); because LOOK is
         * listed before READ here, without this guard LOOK captured
         * 2027 and READ stopped working entirely. */
        {
            int k, isCanonical = 0;
            for (k = 0; k < N_SEMANTICS; k++)
                if (kSemantics[k].canonical == id) { isCanonical = 1; break; }
            if (isCanonical) continue;
        }
        for (j = 0; j < gVerbMapCount; j++)
            if (gVerbFrom[j] == id) { dup = 1; break; }
        if (dup || gVerbMapCount >= MAX_VERB_MAP) continue;
        gVerbFrom[gVerbMapCount] = (short)id;
        gVerbTo[gVerbMapCount]   = (short)canonical;
        gVerbMapCount++;
    }
}

static void bind_vocabulary(void) {
    dlog_write_chk(debugOn, "bind_vocabulary %s", MAC_ARCH_STR);
    int i;
    gVerbMapCount = 0;
    for (i = 0; i < N_SEMANTICS; i++)
        map_all(kSemantics[i].words, kSemantics[i].canonical);
    gm_null = resolve_first("null|nowhe", 0);
    gm_back = resolve_first("back|retur", 0);
    gm_cave = resolve_first("cave", 0);
    gm_look = resolve_first("look|l|see|exami", 0);   /* motion form only */
}

/* Translates a campaign verb id into the canonical one the dispatch
 * expects. Ids that need no translation pass through untouched. */
static int canonical_verb(int id) {
    int i;
    for (i = 0; i < gVerbMapCount; i++)
        if (gVerbFrom[i] == id) return gVerbTo[i];
    return id;
}

/* Resolves a word the campaign's own vocabulary does not know, by
 * matching it against the synonym lists above and returning whatever
 * this campaign uses for that action. Returns -1 if it is genuinely
 * unknown. Never consulted for words the campaign DOES define, so it
 * cannot override a campaign's own meaning. */
static int alias_lookup(const char *trunc) {
    int i;
    for (i = 0; i < N_SEMANTICS; i++) {
        const char *p = kSemantics[i].words;
        char buf[16];
        while (*p) {
            int n = 0;
            while (*p && *p != '|' && n < 15) buf[n++] = *p++;
            buf[n] = '\0';
            while (*p == '|') p++;
            if (n && strcmp(buf, trunc) == 0) {
                /* LOOK may be a motion in this campaign */
                if (kSemantics[i].canonical == A_BRIEF && gm_look >= 0)
                    return gm_look;
                {
                    int id = resolve_first(kSemantics[i].words, 1);
                    return id >= 0 ? id : kSemantics[i].canonical;
                }
            }
        }
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Vocabulary -- real table, 5-character truncation like the original  */
/* ------------------------------------------------------------------ */
/* Word classes, matching the id ranges the data files use. */
#define WANT_ANY    0
#define WANT_VERB   1   /* motion (<1000) or action (2000-2999) */
#define WANT_OBJECT 2   /* 1000-1999 */

/* Looks a word up, preferring a given class.
 *
 * The 5-character truncation makes genuine collisions unavoidable, and
 * the original data relies on them: "steps" is BOTH motion 34 and
 * object 1007, and "rod"/"wand" name objects 1005 and 1006. The
 * original resolves this by asking for a class -- its vocab() takes a
 * type argument -- so a verb slot looks for a verb and an object slot
 * looks for an object. Without that, "take steps" could never find the
 * object, because the motion always matched first.
 *
 * Falls back to any class, so a word that exists in only one form
 * still resolves wherever it appears. */
static int lookup_word_typed(const char *word, int want) {
    char full[32], trunc[ADV_VOCAB_TRUNC + 1];
    int n = 0, pass, i, best = -1;

    while (word[n] && n < 31) {
        full[n] = (char)tolower((unsigned char)word[n]);
        n++;
    }
    full[n] = '\0';
    for (i = 0; i < ADV_VOCAB_TRUNC && full[i]; i++) trunc[i] = full[i];
    trunc[i] = '\0';

    /* Pass 0 matches the whole word, pass 1 only its first five
     * characters. Trying exact first keeps NORTHEAST distinct from
     * NORTH in campaigns that store whole words, while the truncated
     * pass still matches the classic files, whose vocabulary is
     * already cut to five. */
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < advent_vocab_count; i++) {
            const char *vw = advent_vocab[i].word;
            int id;
            if (pass == 0) {
                if (strcmp(vw, full) != 0) continue;
            } else {
                if (strncmp(vw, trunc, ADV_VOCAB_TRUNC) != 0) continue;
            }
            id = advent_vocab[i].id;
            if (best < 0) best = id;
            if (want == WANT_OBJECT && ADV_IS_OBJECT(id)) return id;
            if (want == WANT_VERB && (ADV_IS_MOTION(id) || ADV_IS_ACTION(id))) return id;
        }
        if (best >= 0) return best;
    }

    /* campaign extras, then the common-sense synonyms */
    {
        int id = adv_lookup_word(trunc);
        if (id >= 0) return id;
    }
    return alias_lookup(trunc);
}

static int lookup_word(const char *word) {
    return lookup_word_typed(word, WANT_ANY);
}

int parse_command(char *buf, int *verb_id, int *obj_idx) {
    dlog_write_chk(debugOn, "parse_command %s", MAC_ARCH_STR);
    char w1[32], w2[32];
    int id1, id2;

    *verb_id = 0; *obj_idx = 0;
    w1[0] = w2[0] = '\0';
    buf[strcspn(buf, "\n\r")] = '\0';
    sscanf(buf, "%31s %31s", w1, w2);
    if (!w1[0]) return 0;

    id1 = lookup_word_typed(w1, WANT_VERB);
    if (id1 < 0) {
        adv_printf("I don't know the word \"%s\".\n", w1);
        return 0;
    }
    *verb_id = id1;

    if (w2[0]) {
        id2 = lookup_word_typed(w2, WANT_OBJECT);
        if (id2 >= 0 && ADV_IS_OBJECT(id2))
            *obj_idx = ADV_OBJECT_NUM(id2);
        else if (id2 >= 0 && ADV_IS_MOTION(id2) && ADV_IS_ACTION(id1))
            *obj_idx = 0;
    }
    /* A bare object word means "take it" is not assumed; the caller
     * decides. A bare motion word is handled as movement. */
    return 1;
}

/* ------------------------------------------------------------------ */
/* Movement -- driven entirely by the real travel table               */
/* ------------------------------------------------------------------ */
static int condition_met(int cond) {
    if (ADV_COND_ALWAYS(cond)) return 1;
    if (ADV_COND_IS_CHANCE(cond)) return (rand() % 100) < cond;
    if (ADV_COND_IS_CARRY(cond)) return carrying(ADV_COND_CARRY_OBJ(cond));
    if (ADV_COND_IS_PRESENT(cond)) return object_here(ADV_COND_PRESENT_OBJ(cond));
    if (ADV_COND_IS_PROP(cond)) {
        /* Blocked WHILE the property matches -- see the macro comment.
         * e.g. cond 303 on the grate descent = "no entry while the
         * grate's prop is 0 (locked)". */
        int o = ADV_COND_PROP_OBJ(cond);
        if (o < 1 || o > advent_object_count) return 0;
        return obj_prop[o] != ADV_COND_PROP_BLOCK_VALUE(cond);
    }
    return 1;
}

static int special_travel(int dest, int *newloc);   /* defined below */
static int condition_met(int cond);                 /* defined below */

/* Motions march() handles before ever consulting the travel table.
 * Ids resolved from the real vocabulary: LOOK 57, CAVE 67, BACK 8,
 * NULL 21. Without these, LOOK falls through to the travel table --
 * which has no entry for it -- and answers "there is no way to go that
 * direction", which is what it used to do here. */
#define M_NULL  21
#define M_BACK   8
#define M_LOOK  57
#define M_CAVE  67

static int look_detail;   /* march()'s detail counter */

static void do_motion(int motion) {
    dlog_write_chk(debugOn, "do_motion %s", MAC_ARCH_STR);
    int i, sawEntry = 0;

    if (gm_null >= 0 && motion == gm_null) return;
    if (gm_cave >= 0 && motion == gm_cave) {
        adv_message(player_room < 8 ? 57 : 58);
        return;
    }
    if (gm_look >= 0 && motion == gm_look) {
        /* The original nags three times about the cost of redescribing,
         * then simply obliges. */
        if (look_detail++ < 3) adv_message(15);
        visited[player_room] = 0;      /* force the full description */
        describe_room(1);
        return;
    }
    if (gm_back >= 0 && motion == gm_back) {
        /* mback(): retrace your last move if a route exists. */
        int target = old_room;
        if (target < 1 || target > ADV_MAX_ROOM || target == player_room) {
            adv_message(91);
            return;
        }
        for (i = 0; i < advent_travel_count; i++) {
            const AdvTravel *t = &advent_travel[i];
            if (t->from == player_room && t->dest == target &&
                condition_met(t->cond)) {
                old_room = player_room;
                player_room = target;
                dark_warned = 0;
                describe_room(0);
                return;
            }
        }
        adv_message(140);              /* "you can't get there from here" */
        return;
    }

    for (i = 0; i < advent_travel_count; i++) {
        const AdvTravel *t = &advent_travel[i];
        if (t->from != player_room) continue;
        if (t->motion != motion) continue;
        sawEntry = 1;
        if (!condition_met(t->cond)) continue;

        if (ADV_DEST_IS_MESSAGE(t->dest)) {
            adv_message(ADV_DEST_MESSAGE_NUM(t->dest));
            return;
        }
        if (ADV_DEST_IS_SPECIAL(t->dest)) {
            /* subr.c specials(): the Plover passage, the emerald
             * hand-off and the troll bridge. */
            int newloc = player_room;
            int fatal = special_travel(t->dest, &newloc);
            if (newloc >= 1 && newloc <= ADV_MAX_ROOM && newloc != player_room) {
                old_room = player_room;
                player_room = newloc;
                dark_warned = 0;
            }
            if (fatal) { player_died(NULL); return; }
            describe_room(0);
            return;
        }
        if (t->dest >= 1 && t->dest <= ADV_MAX_ROOM) {
            old_room = player_room;
            player_room = t->dest;
            dark_warned = 0;
            if (!(advent_rooms[player_room].cond & ADV_LIGHTED_BIT))
                turns_underground++;
            describe_room(0);
            return;
        }
    }

    if (sawEntry) adv_puts("You can't get there from here.");
    else          adv_puts("There is no way to go that direction.");
}

/* ------------------------------------------------------------------ */
/* Inventory / taking / dropping                                       */
/* ------------------------------------------------------------------ */
/* main.c case 20: the bear is listed separately (message 141), and an
 * empty inventory gets message 98. */
static void print_inventory(void) {
    dlog_write_chk(debugOn, "print_inventory %s", MAC_ARCH_STR);
    int i, any = 0;
    for (i = 1; i <= advent_object_count; i++) {
        if (i == O_BEAR || obj_place[i] != CARRIED) continue;
        if (!advent_objects[i].name) continue;
        if (!any) { adv_message(99); any = 1; }
        adv_printf("     %s\n", advent_objects[i].name);
    }
    if (carrying(O_BEAR)) { adv_message(141); any = 1; }
    if (!any) adv_message(98);
}

/* ==================================================================
 * ACTION LOGIC -- transcribed from the original's subr.c
 * ------------------------------------------------------------------
 * Everything below follows trtake/trdrop/dropper/tropen/trkill/
 * trtoss/trfeed. Message numbers are the originals. Where this engine
 * differs it is noted inline; the only structural difference is that
 * the dragon's yes/no question is handled with a pending-question
 * flag, because this engine is fed one line at a time rather than
 * calling getin() mid-action.
 * ================================================================== */

/* "I don't understand" -- message 60 in the original's rotation. */
static int interrogative_msg(void) { return 60; }

/* The original's yes() compares the raw input against "y"/"yes"; these
 * are deliberately NOT vocabulary words, so a question must be answered
 * before the parser ever sees the line. */
static int line_says_yes(const char *line) {
    char w[16];
    int i = 0;
    while (*line == ' ') line++;
    while (line[i] && line[i] != ' ' && line[i] != '\n' &&
           line[i] != '\r' && i < 15) {
        w[i] = (char)tolower((unsigned char)line[i]);
        i++;
    }
    w[i] = '\0';
    return strcmp(w, "y") == 0 || strcmp(w, "yes") == 0;
}

/* liq()/liqloc() -- subr.c. The bottle's prop encodes what is in it
 * (0 = water, 2 = oil, 1 = empty); a room's cond bits say what can be
 * drawn there. */
static int bottle_contents(void) {
    if (obj_prop[O_BOTTLE] == 0) return O_WATER;
    if (obj_prop[O_BOTTLE] == 2) return O_OIL;
    return 0;
}
static int room_liquid(int loc) {
    unsigned short c;
    if (loc < 1 || loc > ADV_MAX_ROOM) return 0;
    c = advent_rooms[loc].cond;
    if (!(c & 4)) return 0;          /* no liquid here at all */
    return (c & 2) ? O_OIL : O_WATER;
}

/* trfill() -- subr.c 9220 */
static void fill_object(int obj) {
    dlog_write_chk(debugOn, "fill_object %s", MAC_ARCH_STR);
    int spk;
    if (obj == O_VASE) {
        spk = 29;
        if (room_liquid(player_room) == 0) spk = 144;
        if (room_liquid(player_room) == 0 || !carrying(O_VASE)) { adv_message(spk); return; }
        adv_message(145);
        obj_prop[O_VASE] = 2;
        obj_fixed[O_VASE] = -1;
        obj_move(O_VASE, player_room);
        return;
    }
    if (obj != 0 && obj != O_BOTTLE) { adv_message(29); return; }
    if (obj == 0 && !object_here(O_BOTTLE)) { adv_message(60); return; }
    spk = 107;
    if (room_liquid(player_room) == 0) spk = 106;
    if (bottle_contents() != 0) spk = 105;
    if (spk != 107) { adv_message(spk); return; }
    obj_prop[O_BOTTLE] = (advent_rooms[player_room].cond & 2) ? 2 : 0;
    if (bottle_contents() == O_OIL) spk = 108;
    adv_message(spk);
}

/* main.c 9150 -- drink */
static void drink_object(int obj) {
    dlog_write_chk(debugOn, "drink_object %s", MAC_ARCH_STR);
    if (obj != O_WATER && obj != 0) { adv_message(110); return; }
    if (room_liquid(player_room) != O_WATER &&
        (bottle_contents() != O_WATER || !object_here(O_BOTTLE))) {
        adv_message(110); return;
    }
    if (bottle_contents() == O_WATER && object_here(O_BOTTLE)) {
        obj_prop[O_BOTTLE] = 1;          /* emptied */
        adv_message(74);
    } else {
        adv_message(73);                 /* you drink from the stream */
    }
}

/* main.c 9130 -- pour */
static void pour_object(int obj) {
    dlog_write_chk(debugOn, "pour_object %s", MAC_ARCH_STR);
    if (obj == O_BOTTLE || obj == 0) obj = bottle_contents();
    if (obj == 0) { adv_message(60); return; }
    if (!carrying(obj) && !carrying(O_BOTTLE)) { adv_message(29); return; }
    if (obj != O_OIL && obj != O_WATER) { adv_message(78); return; }
    obj_prop[O_BOTTLE] = 1;
    obj_place[obj] = NOWHERE;
    if (!obj_at(O_PLANT) && !obj_at(O_DOOR)) { adv_message(77); return; }
    if (obj_at(O_DOOR)) {                    /* 9132: oiling the hinges */
        obj_prop[O_DOOR] = (obj == O_OIL) ? 1 : 0;
        adv_message(113 + obj_prop[O_DOOR]);
        return;
    }
    if (obj != O_WATER) { adv_message(112); return; }
    {   /* watering the beanstalk; the message comes BEFORE the update */
        const AdvObject *pl = &advent_objects[O_PLANT];
        int idx = obj_prop[O_PLANT] + 1;
        if (pl->props && idx >= 0 && idx < pl->propCount) adv_puts(pl->props[idx]);
    }
    obj_prop[O_PLANT] = (obj_prop[O_PLANT] + 2) % 6;
    obj_prop[O_PLANT2] = obj_prop[O_PLANT] / 2;
    describe_room(0);
}

/* trtake() -- subr.c 9010 */
static void take_object(int obj) {
    dlog_write_chk(debugOn, "take_object %s", MAC_ARCH_STR);
    int spk = 25;

    if (obj < 1 || obj > advent_object_count || !advent_objects[obj].name) {
        adv_puts("I see no such thing here."); return;
    }
    if (carrying(obj)) { adv_message(24); return; }        /* already have it */

    if (obj == O_PLANT && obj_prop[O_PLANT] <= 0)     spk = 115;
    if (obj == O_BEAR  && obj_prop[O_BEAR] == 1)      spk = 169;
    if (obj == O_CHAIN && obj_prop[O_BEAR] != 0)      spk = 170;
    if (obj_fixed[obj] != 0) { adv_message(spk); return; }

    /* Liquids are carried in the bottle, never on their own. */
    if (obj == O_WATER || obj == O_OIL) {
        if (object_here(O_BOTTLE) && obj_prop[O_BOTTLE] == 0) {
            obj = O_BOTTLE;
        } else {
            if (obj_prop[O_BOTTLE] != 1) spk = 105;
            if (!carrying(O_BOTTLE))     spk = 104;
            adv_message(spk); return;
        }
    }

    /* The seven-item carry limit (message 92). */
    if (holding_count >= ADV_CARRY_LIMIT) { adv_message(92); return; }

    if (obj == O_BIRD && obj_prop[O_BIRD] == 0) {
        if (carrying(O_ROD) || carrying(O_ROD2)) { adv_message(26); return; }
        if (!carrying(O_CAGE))                   { adv_message(27); return; }
        obj_prop[O_BIRD] = 1;
    }
    /* bird and cage travel together once the bird is caged */
    if ((obj == O_BIRD || obj == O_CAGE) && obj_prop[O_BIRD] != 0)
        obj_move(O_BIRD + O_CAGE - obj, CARRIED);

    obj_move(obj, CARRIED);
    obj_place2[obj] = NOWHERE;
    /* trtake(): a liquid travels with the bottle, so its place follows.
     * Without this the liquid is never "carried" and POUR refuses. */
    if (obj == O_BOTTLE) {
        int k = bottle_contents();
        if (k) obj_place[k] = CARRIED;
    }
    adv_message(54);                                        /* "OK" */
}

/* dropper() -- subr.c 9021 */
static void dropper(int obj) {
    if (obj == O_BOTTLE) {           /* the liquid goes down with it */
        int k = bottle_contents();
        if (k) obj_place[k] = NOWHERE;
    }
    if (obj == O_CAGE && obj_prop[O_BIRD] != 0) obj_move(O_BIRD, player_room);
    if (obj == O_BIRD) obj_prop[O_BIRD] = 0;
    obj_move(obj, player_room);
}

/* trdrop() -- subr.c 9020 */
static void drop_object(int obj) {
    dlog_write_chk(debugOn, "drop_object %s", MAC_ARCH_STR);
    if (carrying(O_ROD2) && obj == O_ROD && !carrying(O_ROD)) obj = O_ROD2;
    if (!carrying(obj)) { adv_message(29); return; }

    /* the bird routs the snake */
    if (obj == O_BIRD && object_here(O_SNAKE)) {
        adv_message(30);
        obj_destroy(O_SNAKE);
        obj_prop[O_SNAKE] = 1;
        dropper(obj); return;
    }
    /* coins in the vending machine buy batteries */
    if (obj == O_COINS && object_here(O_VEND)) {
        obj_destroy(O_COINS);
        obj_move(O_BATTERIES, player_room);
        {
            const AdvObject *b = &advent_objects[O_BATTERIES];
            if (b->props && b->propCount > 0) adv_puts(b->props[0]);
        }
        return;
    }
    /* the dragon eats the bird */
    if (obj == O_BIRD && obj_at(O_DRAGON) && obj_prop[O_DRAGON] == 0) {
        adv_message(154);
        obj_destroy(O_BIRD);
        obj_prop[O_BIRD] = 0;
        return;
    }
    /* the bear frightens the troll off the bridge */
    if (obj == O_BEAR && obj_at(O_TROLL)) {
        adv_message(163);
        obj_move(O_TROLL, NOWHERE);
        obj_place2[O_TROLL] = NOWHERE;
        obj_move(O_TROLL2, advent_objects[O_TROLL].initLoc);
        obj_place2[O_TROLL2] = advent_objects[O_TROLL].initLoc2;
        obj_prop[O_TROLL] = 2;
        dropper(obj); return;
    }
    /* the ming vase needs the pillow */
    if (obj != O_VASE || player_room == advent_objects[O_PILLOW].initLoc) {
        adv_message(54);
        dropper(obj); return;
    }
    obj_prop[O_VASE] = 2;
    if (obj_at(O_PILLOW)) obj_prop[O_VASE] = 0;
    {
        const AdvObject *v = &advent_objects[O_VASE];
        int idx = obj_prop[O_VASE] + 1;
        if (v->props && idx < v->propCount) adv_puts(v->props[idx]);
    }
    if (obj_prop[O_VASE] != 0) obj_fixed[O_VASE] = -1;
    dropper(obj);
}

/* tropen() -- subr.c 9040; handles both open/unlock and close/lock */
static void open_close(int obj, int locking) {
    dlog_write_chk(debugOn, "open_close %s", MAC_ARCH_STR);
    int spk;

    if (obj == O_CLAM || obj == O_OYSTER) {
        int k = (obj == O_OYSTER) ? 1 : 0;
        spk = 124 + k;
        if (carrying(obj))        spk = 120 + k;
        if (!carrying(O_TRIDENT)) spk = 122 + k;
        if (locking)              spk = 61;
        if (spk != 124) { adv_message(spk); return; }
        obj_destroy(O_CLAM);
        obj_move(O_OYSTER, player_room);
        obj_move(O_PEARL, 105);          /* the pearl ends up in room 105 */
        adv_message(spk);
        return;
    }

    spk = 33;
    if (obj == O_DOOR)  spk = 111;
    if (obj == O_DOOR && obj_prop[O_DOOR] == 1) spk = 54;
    if (obj == O_CAGE)  spk = 32;
    if (obj == O_KEYS)  spk = 55;
    if (obj == O_GRATE || obj == O_CHAIN) spk = 31;
    if (spk != 31 || !object_here(O_KEYS)) { adv_message(spk); return; }

    if (obj == O_CHAIN) {
        if (locking) {
            spk = 172;
            if (obj_prop[O_CHAIN] != 0) spk = 34;
            if (player_room != advent_objects[O_CHAIN].initLoc) spk = 173;
            if (spk != 172) { adv_message(spk); return; }
            obj_prop[O_CHAIN] = 2;
            if (carrying(O_CHAIN)) obj_move(O_CHAIN, player_room);
            obj_fixed[O_CHAIN] = -1;
            adv_message(spk);
            return;
        }
        spk = 171;
        if (obj_prop[O_BEAR] == 0)  spk = 41;
        if (obj_prop[O_CHAIN] == 0) spk = 37;
        if (spk != 171) { adv_message(spk); return; }
        obj_prop[O_CHAIN] = 0;
        obj_fixed[O_CHAIN] = 0;
        if (obj_prop[O_BEAR] != 3) obj_prop[O_BEAR] = 2;
        obj_fixed[O_BEAR] = 2 - obj_prop[O_BEAR];
        adv_message(spk);
        return;
    }

    /* The grate. The original computes the message arithmetically:
     * 34 + old prop + 2 * new prop, which yields 34 "already locked",
     * 35 "now locked", 36 "now unlocked", 37 "already unlocked". */
    {
        int k = 34 + obj_prop[O_GRATE];
        obj_prop[O_GRATE] = locking ? 0 : 1;
        k = k + 2 * obj_prop[O_GRATE];
        adv_message(k);
    }
}

/* trkill() -- subr.c 9120 */
static void kill_object(int obj) {
    dlog_write_chk(debugOn, "kill_object %s", MAC_ARCH_STR);
    int spk = 44;

    if (obj == O_BIRD) {
        adv_message(137);
        obj_destroy(O_BIRD);
        obj_prop[O_BIRD] = 0;
        adv_message(45);
        return;
    }
    if (obj == O_CLAM || obj == O_OYSTER) spk = 150;
    if (obj == O_SNAKE)  spk = 46;
    if (obj == O_TROLL)  spk = 157;
    if (obj == O_BEAR)   spk = 165 + (obj_prop[O_BEAR] + 1) / 2;
    if (obj == O_DRAGON) spk = 147;

    if (obj != O_DRAGON || obj_prop[O_DRAGON] != 0) { adv_message(spk); return; }

    /* "With what?  Your bare hands?" -- the answer arrives next turn. */
    adv_message(49);
    pending_dragon = 1;
}

/* The second half of trkill()'s dragon branch, once the player says yes. */
static void dragon_slain(void) {
    dlog_write_chk(debugOn, "dragon_slain %s", MAC_ARCH_STR);
    int k, i;
    const AdvObject *d = &advent_objects[O_DRAGON];
    if (d->props && d->propCount > 1) adv_puts(d->props[1]);
    obj_prop[O_DRAGON] = 2;
    obj_prop[O_RUG] = 0;
    k = (d->initLoc + d->initLoc2) / 2;      /* the two halves merge */
    obj_place2[O_DRAGON] = NOWHERE;
    obj_place2[O_RUG] = NOWHERE;
    obj_move(O_DRAGON, k);
    obj_move(O_RUG, k);
    for (i = 1; i <= advent_object_count; i++)
        if (obj_place[i] == d->initLoc || obj_place[i] == d->initLoc2)
            obj_move(i, k);
    player_room = k;
    describe_room(1);
}

/* trtoss() -- subr.c 9170 */
static void throw_object(int obj);

/* trfeed() -- subr.c 9210 */
static void feed_object(int obj) {
    dlog_write_chk(debugOn, "feed_object %s", MAC_ARCH_STR);
    int spk;
    if (obj == O_BIRD) { adv_message(100); return; }
    if (obj == O_SNAKE || obj == O_DRAGON || obj == O_TROLL) {
        spk = 102;
        if (obj == O_DRAGON && obj_prop[O_DRAGON] != 0) spk = 110;
        if (obj == O_TROLL) spk = 182;
        if (obj != O_SNAKE || !object_here(O_BIRD)) { adv_message(spk); return; }
        adv_message(101);
        obj_destroy(O_BIRD);
        obj_prop[O_BIRD] = 0;
        return;
    }
    if (obj == O_BEAR) {
        if (obj_prop[O_BEAR] == 0) spk = 102;
        else if (obj_prop[O_BEAR] == 3) spk = 110;
        else spk = 0;
        if (!object_here(O_FOOD)) { adv_message(spk ? spk : 102); return; }
        obj_destroy(O_FOOD);
        obj_prop[O_BEAR] = 1;
        obj_fixed[O_AXE] = 0;
        obj_prop[O_AXE] = 0;
        adv_message(168);
        return;
    }
    adv_message(14);
}

static void throw_object(int obj) {
    dlog_write_chk(debugOn, "throw_object %s", MAC_ARCH_STR);
    if (carrying(O_ROD2) && obj == O_ROD && !carrying(O_ROD)) obj = O_ROD2;
    if (!carrying(obj)) { adv_message(29); return; }

    /* a treasure buys off the troll */
    if (obj >= O_FIRST_TREASURE && obj <= O_LAST_TREASURE && obj_at(O_TROLL)) {
        adv_message(159);
        obj_move(obj, NOWHERE);
        obj_move(O_TROLL, NOWHERE);
        obj_place2[O_TROLL] = NOWHERE;
        obj_move(O_TROLL2, advent_objects[O_TROLL].initLoc);
        obj_place2[O_TROLL2] = advent_objects[O_TROLL].initLoc2;
        return;
    }
    if (obj == O_FOOD && object_here(O_BEAR)) { feed_object(O_BEAR); return; }
    if (obj != O_AXE) { drop_object(obj); return; }

    if (obj_at(O_DRAGON) && obj_prop[O_DRAGON] == 0) {
        adv_message(152); obj_move(O_AXE, player_room); return;
    }
    if (obj_at(O_TROLL)) {
        adv_message(158); obj_move(O_AXE, player_room); return;
    }
    if (object_here(O_BEAR) && obj_prop[O_BEAR] == 0) {
        adv_message(164);
        obj_move(O_AXE, player_room);
        obj_fixed[O_AXE] = -1;
        obj_prop[O_AXE] = 1;
        return;
    }
    kill_object(0);
}

/* ------------------------------------------------------------------ */
/* Scoring -- thresholds straight from the data file (section 10)      */
/* ------------------------------------------------------------------ */
/* The original's scoring, transcribed from done.c's score().
 * Treasure values: 12 points normally, 14 for the chest, 16 for
 * anything after it; 2 of those for merely finding it and the rest
 * for banking it in the well house (room 3). The constants below sum
 * to exactly 350, which is the arithmetic check that this reading is
 * right. */
#define ADV_MAX_DIE 3
long adv_score(long *outMax) {
    long scor = 0, mx = 0;
    int i;
    for (i = O_FIRST_TREASURE; i <= O_LAST_TREASURE; i++) {
        int k;
        if (i > advent_object_count || !advent_objects[i].props) continue;
        k = 12;
        if (i == O_CHEST) k = 14;
        if (i > O_CHEST)  k = 16;
        if (obj_prop[i] >= 0) scor += 2;                       /* found it */
        if (obj_place[i] == R_BUILDING && obj_prop[i] == 0)
            scor += k - 2;                                     /* banked it */
        mx += k;
    }
    scor += (long)(ADV_MAX_DIE - deaths) * 10;
    mx   += (long)ADV_MAX_DIE * 10;
    scor += 4;   mx += 4;        /* not having given up */
    if (dflag != 0) scor += 25;
    mx += 25;                    /* getting deep enough to rouse the dwarves */
    if (closing_now) scor += 25;
    mx += 25;                    /* surviving to the closing sequence */
    if (cave_closed) {           /* done.c's blast bonuses */
        if (endgame_bonus == 0)   scor += 10;
        if (endgame_bonus == 135) scor += 25;
        if (endgame_bonus == 134) scor += 30;
        if (endgame_bonus == 133) scor += 45;
    }
    mx += 45;
    if (obj_place[16] == 108) scor++;   /* magazine left at Witt's End */
    mx += 1;
    scor += 2;   mx += 2;
    for (i = 1; i <= ADV_MAX_HINT; i++) {     /* hints cost points */
        const AdvHint *h;
        if (!hint_taken[i]) continue;
        h = find_hint(i);
        if (h) scor -= h->cost;
    }
    if (scor < 0) scor = 0;
    if (outMax) *outMax = mx;
    return scor;
}

static void print_score(void) {
    dlog_write_chk(debugOn, "print_score %s", MAC_ARCH_STR);
    long mx = 0;
    long s = adv_score(&mx);
    int i;
    adv_printf("You scored %ld out of a possible %ld using %d turns.\n",
               s, mx, moves);
    for (i = 0; i < advent_class_count; i++) {
        if (s < advent_classes[i].threshold) {
            adv_puts(advent_classes[i].text);
            if (i + 1 < advent_class_count)
                adv_printf("To achieve the next higher rating, you need %ld more point%s.\n",
                           advent_classes[i].threshold - s,
                           (advent_classes[i].threshold - s) == 1 ? "" : "s");
            return;
        }
    }
    if (advent_class_count)
        adv_puts(advent_classes[advent_class_count - 1].text);
}

/* ------------------------------------------------------------------ */
/* Verb dispatch                                                       */
/* ------------------------------------------------------------------ */
/* Action-word ids come from advent_data.h, which generates them
 * directly from the real vocabulary -- hand-copying them got
 * several wrong (open is 2004 not 2003, kill is 2012 not 2010). */


/* Case-insensitive substring search, for matching message text. */
static int contains_ci(const char *hay, const char *needle) {
    int i, j;
    if (!hay || !needle) return 0;
    for (i = 0; hay[i]; i++) {
        for (j = 0; needle[j]; j++) {
            char a = hay[i + j], b = needle[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
        }
        if (!needle[j]) return 1;
    }
    return 0;
}

/* Some objects carry their readable text in the MESSAGE table rather
 * than in a property state -- Long 751's billboard is the example: its
 * property text is only a paragraph separator, while the wording lives
 * in two messages, one for the front and one for the back.
 *
 * Rather than hard-coding those message numbers (which would only ever
 * work for one campaign), find them by content: a message naming the
 * object and saying it "reads", or one about the "back of" it. The
 * object's two placements tell us which side the player is standing
 * on. This is an inference from the data, not from the original source
 * -- but it is a narrow one, and the alternative is a billboard that
 * cannot be read at all. */
static int message_about_object(int obj) {
    const char *name = advent_objects[obj].name;
    int i, atBack;
    if (!name || !name[0]) return -1;
    atBack = (advent_objects[obj].initLoc2 > 0 &&
              player_room == advent_objects[obj].initLoc2);
    for (i = 1; i < advent_message_count; i++) {
        const char *m = advent_messages[i];
        if (!m || !contains_ci(m, name)) continue;
        if (atBack) {
            if (contains_ci(m, "back of")) return i;
        } else {
            if (contains_ci(m, "reads")) return i;
        }
    }
    return -1;
}

/* True if a property string is real text rather than filler. Long 751
 * gives several objects a property of just ">$<", its paragraph
 * separator, which means "nothing to show here" -- the billboard is
 * one of them, and treating that as text made READ BILLBOARD print an
 * empty line instead of the sign. */
static int has_text(const char *s) {
    const char *p;
    if (!s) return 0;
    for (p = s; *p; p++) {
        if (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') continue;
        if (p[0] == '>' && p[1] == '$' && p[2] == '<') { p += 2; continue; }
        return 1;
    }
    return 0;
}

void do_verb(int verb_id, int obj_idx, char *arg) {
    dlog_write_chk(debugOn, "do_verb %s", MAC_ARCH_STR);
    (void)arg;

    if (ADV_IS_MOTION(verb_id)) { do_motion(verb_id); return; }

    /* Campaigns number their verbs differently; translate to the id
     * this switch was written against. See bind_vocabulary(). */
    verb_id = canonical_verb(verb_id);

    switch (verb_id) {
        case A_TAKE:      take_object(obj_idx);           break;
        case A_DROP:      drop_object(obj_idx);           break;
        case A_OPEN:      open_close(obj_idx, 0);         break;
        case A_CLOSE:     open_close(obj_idx, 1);         break;
        case A_KILL:      kill_object(obj_idx);           break;
        case A_THROW:     throw_object(obj_idx);          break;
        case A_FEED:      feed_object(obj_idx);           break;
        case A_FILL:      fill_object(obj_idx);           break;
        case A_DRINK:     drink_object(obj_idx);          break;
        case A_POUR:      pour_object(obj_idx);           break;
        case A_INVENTORY: print_inventory();              break;
        case A_SCORE:     print_score();                  break;
        case A_QUIT:      game_over = 2;                  break;
        case A_BRIEF:
            /* Some campaigns make LOOK an action rather than a motion,
             * so both paths have to redescribe the room. */
            visited[player_room] = 0;
            describe_room(1);
            break;
        case A_NOTHING:   adv_message(54);                break;

        case A_ON:
            if (!object_here(O_LAMP)) adv_message(38);
            else { lamp_on = 1; obj_prop[O_LAMP] = 1;
                   adv_message(39); describe_room(0); }
            break;
        case A_OFF:
            if (!object_here(O_LAMP)) adv_message(38);
            else { lamp_on = 0; obj_prop[O_LAMP] = 0; adv_message(40); }
            break;

        case A_WAVE:
            /* main.c 9090: waving the rod at the fissure */
            if (!carrying(obj_idx) &&
                (obj_idx != O_ROD || !carrying(O_ROD2))) { adv_message(29); break; }
            if ((obj_idx != O_ROD && obj_idx != O_ROD2) ||
                !object_here(O_FISSURE) || !carrying(obj_idx)) {
                adv_message(29);
                break;
            }
            obj_prop[O_FISSURE] = !obj_prop[O_FISSURE];
            {
                const AdvObject *f = &advent_objects[O_FISSURE];
                int idx = 2 - obj_prop[O_FISSURE];
                if (f->props && idx >= 0 && idx < f->propCount) adv_puts(f->props[idx]);
            }
            break;

        case A_EAT:
            /* main.c 9140 */
            if (obj_idx == O_FOOD && object_here(O_FOOD)) {
                obj_destroy(O_FOOD); adv_message(72);
            } else if (obj_idx == O_BIRD || obj_idx == O_SNAKE ||
                       obj_idx == O_CLAM || obj_idx == O_OYSTER ||
                       obj_idx == O_DRAGON || obj_idx == O_TROLL ||
                       obj_idx == O_BEAR) {
                adv_message(71);
            } else {
                adv_message(110);
            }
            break;

        case A_READ: {
            /* Generic, so this works in every campaign rather than only
             * for Woods' tablet and magazine. Reads whatever readable
             * thing is actually present. */
            int target = obj_idx;
            if (target < 1 || target > advent_object_count || !object_here(target)) {
                if (object_here(O_TABLET))        target = O_TABLET;
                else if (object_here(O_MAGAZINE)) target = O_MAGAZINE;
                else target = 0;
            }
            if (target >= 1 && target <= advent_object_count && object_here(target)) {
                const AdvObject *o = &advent_objects[target];
                const char *txt = (o->props && obj_prop[target] >= 0 &&
                                   obj_prop[target] < o->propCount)
                                  ? o->props[obj_prop[target]] : NULL;
                if (has_text(txt)) {
                    emit_text(txt);
                } else {
                    int m = message_about_object(target);
                    if (m > 0) adv_message(m);
                    else if (target == O_MAGAZINE) adv_message(190);
                    else adv_puts("There is nothing written on it.");
                }
            } else {
                adv_message(interrogative_msg());
            }
            break;
        }

        case A_FIND:
            if (object_here(obj_idx)) adv_message(94);
            else adv_message(interrogative_msg());
            break;

        case A_BLAST:
            /* main.c 9230: only meaningful once the cave has closed
             * and you have the second rod. */
            if (obj_prop[O_ROD2] < 0 || !cave_closed) {
                adv_message(interrogative_msg());
                break;
            }
            endgame_bonus = 133;
            if (player_room == 115)     endgame_bonus = 134;
            if (object_here(O_ROD2))    endgame_bonus = 135;
            adv_message(endgame_bonus);
            game_over = 1;
            break;

        case A_BREAK:
            /* main.c 9280: only the vase and the mirror can be smashed */
            if (obj_idx == O_VASE && obj_prop[O_VASE] == 0) {
                adv_message(198);
                obj_prop[O_VASE] = 2;
                obj_fixed[O_VASE] = -1;
                obj_move(O_VASE, player_room);
            } else {
                adv_message(interrogative_msg());
            }
            break;

        case A_WAKE:
            adv_message(interrogative_msg());
            break;

        default:
            if (ADV_IS_OBJECT(verb_id)) {
                int o = ADV_OBJECT_NUM(verb_id);
                if (object_here(o)) adv_printf("What do you want to do with the %s?\n",
                                               advent_objects[o].name);
                else adv_message(interrogative_msg());
            } else {
                adv_message(interrogative_msg());
            }
            break;
    }
}



/* ==================================================================
 * HINTS -- subr.c checkhints()
 * ------------------------------------------------------------------
 * A room offers hint N when bit N of its cond word is set. You must
 * loiter there for the hint's `turns` threshold, and each hint has a
 * further trigger condition. Taking one costs points at scoring time.
 * ================================================================== */
static const AdvHint *find_hint(int number) {
    int i;
    for (i = 0; i < advent_hint_count; i++)
        if (advent_hints[i].number == number) return &advent_hints[i];
    return NULL;
}

/* The per-hint trigger conditions, straight from checkhints(). */
static int hint_applies(int hint) {
    switch (hint) {
        case 4:   /* trying to get into the cave without the keys */
            return obj_prop[O_GRATE] == 0 && !object_here(O_KEYS);
        case 5:   /* trying to catch the bird while holding the rod */
            return object_here(O_BIRD) && carrying(O_ROD);
        case 6:   /* stuck at the snake without the bird */
            return object_here(O_SNAKE) && !object_here(O_BIRD);
        case 7:   /* lost in the maze, carrying more than one thing */
            return holding_count > 1;
        case 8:   /* found the emerald but not the pyramid */
            return obj_prop[O_EMERALD] != -1 && obj_prop[O_PYRAMID] == -1;
        case 9:   /* Witt's End */
            return 1;
        default:
            return 0;
    }
}

static void check_hints(void) {
    dlog_write_chk(debugOn, "check_hints %s", MAC_ARCH_STR);
    int hint;
    if (pending_hint || player_room < 1 || player_room > ADV_MAX_ROOM) return;

    for (hint = 4; hint <= 9; hint++) {
        const AdvHint *h = find_hint(hint);
        if (!h || hint_taken[hint]) continue;
        if (!(advent_rooms[player_room].cond & ADV_HINT_BIT(hint))) {
            hint_timer[hint] = -1;
        }
        hint_timer[hint]++;
        if (hint_timer[hint] < h->turns) continue;
        hint_timer[hint] = 0;
        if (!hint_applies(hint)) continue;
        adv_message(h->question);       /* "Are you tired of ...?" */
        pending_hint = hint;
        pending_hint_stage = 1;
        return;
    }
}

/* Consumes a yes/no answer aimed at the hint exchange.
 * Returns 1 if it handled the line. */
static int hint_answer(const char *line) {
    const AdvHint *h;
    int yes;
    if (!pending_hint) return 0;
    h = find_hint(pending_hint);
    yes = line_says_yes(line);

    if (pending_hint_stage == 1) {
        if (!yes) { pending_hint = 0; adv_message(54); return 1; }
        adv_printf("I am prepared to give you a hint, but it will cost you %d points.\n",
                   h ? h->cost : 0);
        adv_message(175);               /* "Do you want the hint?" */
        pending_hint_stage = 2;
        return 1;
    }
    if (yes && h) {
        hint_taken[pending_hint] = 1;
        adv_message(h->answer);
    } else {
        adv_message(54);
    }
    pending_hint = 0;
    return 1;
}

/* ==================================================================
 * DWARVES AND THE PIRATE -- transcribed from subr.c fdwarf()
 * ------------------------------------------------------------------
 * dflag 0: no dwarves yet. 1: you've been deep enough to arm them.
 * 2+: they are loose and throwing knives. Index 6 is the pirate, who
 * steals treasures away to his chest at room 114.
 * ================================================================== */

static int room_forced(int loc) {
    /* the original's forced(): cond == 2 means you are moved onward */
    if (loc < 1 || loc > ADV_MAX_ROOM) return 0;
    return advent_rooms[loc].cond == 2;
}

/* One legal onward step for a dwarf, chosen from the real travel table
 * with the original's exclusions (never above 300, never below room 15,
 * never straight back, never a forced room, never a 100% condition). */
static int dwarf_step(int idx) {
    int cand[24], n = 0, i;
    for (i = 0; i < advent_travel_count && n < 20; i++) {
        const AdvTravel *t = &advent_travel[i];
        int d = t->dest;
        if (t->from != dwarf_loc[idx]) continue;
        if (d > 300 || d < 15) continue;
        if (d == dwarf_oldloc[idx] || d == dwarf_loc[idx]) continue;
        if (room_forced(d)) continue;
        if (t->cond == 100) continue;
        cand[n++] = d;
    }
    if (n == 0) return dwarf_oldloc[idx];
    return cand[rand() % n];
}

static void pirate_turn(void) {
    int j, sawTreasure = 0, carryingTreasure = 0;
    if (player_room == ADV_CHLOC || obj_prop[O_CHEST] >= 0) return;
    for (j = O_FIRST_TREASURE; j <= O_LAST_TREASURE; j++) {
        if (j > advent_object_count || !advent_objects[j].name) continue;
        /* the pyramid is ignored in its own room and the emerald's */
        if (j == O_PYRAMID &&
            (player_room == advent_objects[O_PYRAMID].initLoc ||
             player_room == advent_objects[O_EMERALD].initLoc)) continue;
        if (carrying(j)) { carryingTreasure = 1; break; }
        if (object_here(j)) sawTreasure = 1;
    }
    if (carryingTreasure) {
        adv_message(128);                 /* "...bearded pirate..." */
        obj_move(O_CHEST, ADV_CHLOC);
        obj_move(36, ADV_CHLOC2);         /* the taunting message */
        for (j = O_FIRST_TREASURE; j <= O_LAST_TREASURE; j++) {
            if (j > advent_object_count || !advent_objects[j].name) continue;
            if (j == O_PYRAMID &&
                (player_room == advent_objects[O_PYRAMID].initLoc ||
                 player_room == advent_objects[O_EMERALD].initLoc)) continue;
            if (carrying(j)) obj_move(j, ADV_CHLOC);
        }
        dwarf_loc[6] = dwarf_oldloc[6] = ADV_CHLOC;
        dwarf_seen[6] = 0;
        return;
    }
    (void)sawTreasure;
    if (dwarf_oldloc[6] != dwarf_loc[6] && (rand() % 100) < 20)
        adv_message(127);                 /* you hear someone else */
}

/* fdwarf() proper. Returns 1 if the player was killed. */
static int dwarves_turn(void) {
    dlog_write_chk(debugOn, "dwarves_turn %s", MAC_ARCH_STR);
    int i, dtotal = 0, attack = 0, stick = 0;

    if (player_room == 0 || room_forced(player_room)) return 0;

    if (dflag == 0) {
        if (player_room >= 15) dflag = 1;
        return 0;
    }
    if (dflag == 1) {
        if (player_room < 15 || (rand() % 100) < 95) return 0;
        dflag = 2;
        for (i = 1; i <= 2; i++)
            if ((rand() % 100) < 50) dwarf_loc[1 + rand() % 5] = 0;
        for (i = 1; i <= 5; i++) {
            if (dwarf_loc[i] == player_room) dwarf_loc[i] = ADV_DALTLC;
            dwarf_oldloc[i] = dwarf_loc[i];
        }
        adv_message(3);                   /* a threatening little dwarf */
        obj_move(O_AXE, player_room);
        return 0;
    }

    for (i = 1; i <= ADV_NDWARVES; i++) {
        if (dwarf_loc[i] == 0) continue;
        {
            int nxt = dwarf_step(i);
            dwarf_oldloc[i] = dwarf_loc[i];
            dwarf_loc[i] = nxt;
        }
        dwarf_seen[i] = (dwarf_seen[i] && player_room >= 15) ||
                        (dwarf_loc[i] == player_room ||
                         dwarf_oldloc[i] == player_room);
        if (!dwarf_seen[i]) continue;
        dwarf_loc[i] = player_room;
        if (i == ADV_NDWARVES) { pirate_turn(); continue; }
        dtotal++;
        if (dwarf_oldloc[i] != dwarf_loc[i]) continue;
        attack++;
        if ((rand() % 1000) < 95 * (dflag - 2)) stick++;
    }

    if (dtotal == 0) return 0;
    if (dtotal != 1)
        adv_printf("There are %d threatening little dwarves in the room with you.\n",
                   dtotal);
    else
        adv_message(4);
    if (attack == 0) return 0;
    if (dflag == 2) dflag = 3;

    if (attack != 1) {
        adv_printf("%d of them throw knives at you!\n", attack);
        if (stick <= 1) {
            adv_message(6 + stick);
            if (stick == 0) return 0;
        } else {
            adv_printf("%d of them get you!\n", stick);
        }
    } else {
        adv_message(5);
        if (stick <= 1) {
            adv_message(52 + stick);
            if (stick == 0) return 0;
        }
    }
    return 1;   /* killed */
}

/* ==================================================================
 * SPECIAL TRAVEL DESTINATIONS -- subr.c specials()/trbridge()
 * ================================================================== */
static int troll_bridge(int *newloc) {
    if (obj_prop[O_TROLL] == 1) {
        const AdvObject *t = &advent_objects[O_TROLL];
        if (t->props && t->propCount > 1) adv_puts(t->props[1]);
        obj_prop[O_TROLL] = 0;
        obj_move(O_TROLL2, NOWHERE); obj_place2[O_TROLL2] = NOWHERE;
        obj_move(O_TROLL, t->initLoc); obj_place2[O_TROLL] = t->initLoc2;
        *newloc = player_room;
        return 0;
    }
    *newloc = advent_objects[O_TROLL].initLoc +
              advent_objects[O_TROLL].initLoc2 - player_room;
    if (obj_prop[O_TROLL] == 0) obj_prop[O_TROLL] = 1;
    if (!carrying(O_BEAR)) return 0;
    adv_message(162);                     /* the bridge buckles */
    obj_prop[O_CHASM] = 1;
    obj_prop[O_TROLL] = 2;
    obj_move(O_BEAR, *newloc);
    obj_fixed[O_BEAR] = -1;
    obj_prop[O_BEAR] = 3;
    return 1;                             /* fatal */
}

/* Returns 1 if the move was fatal. */
static int special_travel(int dest, int *newloc) {
    dlog_write_chk(debugOn, "special_travel %s", MAC_ARCH_STR);
    switch (dest - 300) {
        case 1:      /* the Plover Room's narrow passage */
            *newloc = 99 + 100 - player_room;
            if (holding_count == 0 ||
                (holding_count == 1 && carrying(O_EMERALD))) return 0;
            *newloc = player_room;
            adv_message(117);             /* something won't fit through */
            return 0;
        case 2:      /* the emerald is set down on the way through */
            obj_move(O_EMERALD, player_room);
            *newloc = player_room;
            return 0;
        case 3:
            return troll_bridge(newloc);
        default:
            *newloc = player_room;
            return 0;
    }
}

/* ==================================================================
 * CAVE CLOSING -- subr.c closing()/caveclose()
 * ================================================================== */
static void begin_closing(void) {
    dlog_write_chk(debugOn, "begin_closing %s", MAC_ARCH_STR);
    int i;
    obj_prop[O_GRATE] = obj_prop[O_FISSURE] = 0;
    for (i = 1; i <= ADV_NDWARVES; i++) { dwarf_seen[i] = 0; dwarf_loc[i] = 0; }
    obj_move(O_TROLL, NOWHERE); obj_place2[O_TROLL] = NOWHERE;
    obj_move(O_TROLL2, advent_objects[O_TROLL].initLoc);
    obj_place2[O_TROLL2] = advent_objects[O_TROLL].initLoc2;
    if (obj_prop[O_BEAR] != 3) obj_destroy(O_BEAR);
    obj_prop[O_CHAIN] = 0; obj_fixed[O_CHAIN] = 0;
    obj_prop[O_AXE] = 0;   obj_fixed[O_AXE] = 0;
    adv_message(129);                     /* "the cave is closing" */
    clock1 = -1;
    closing_now = 1;
}

static void close_cave(void) {
    dlog_write_chk(debugOn, "close_cave %s", MAC_ARCH_STR);
    /* The original moves the player to the repository at 115/116 with
     * the dwarves' treasures. This engine performs the relocation and
     * the announcement; the repository's own puzzle content is part of
     * the endgame bonus scoring, which is not implemented. */
    adv_message(132);
    player_room = 115;
    old_room = 115;
    cave_closed = 1;
    closing_now = 0;
    describe_room(1);
}

/* ------------------------------------------------------------------ */
/* Death / reset                                                       */
/* ------------------------------------------------------------------ */
void player_died(const char *reason) {
    dlog_write_chk(debugOn, "player_died %s", MAC_ARCH_STR);
    int i, deathRoom = player_room;
    if (reason && reason[0]) adv_puts(reason);
    else adv_message(23);          /* the original's death line */
    /* done.c asks 81/83/85 in turn and resurrects unless it's the last
     * death. This engine resurrects automatically rather than
     * prompting, but uses the same messages and the same item
     * scattering. */
    if (deaths + 1 >= ADV_MAX_DIE) {
        deaths++;
        adv_message(85);
        game_over = -1;
        return;
    }
    adv_message(deaths == 0 ? 81 : 83);
    deaths++;
    obj_place[O_WATER] = NOWHERE;
    obj_place[O_OIL]   = NOWHERE;
    if (obj_place[O_LAMP] == CARRIED) obj_prop[O_LAMP] = 0;
    for (i = 1; i <= advent_object_count; i++) {
        if (obj_place[i] != CARRIED) continue;
        /* Everything lands where you died -- except the lamp, which the
         * original leaves at End of Road.
         *
         * This MUST go through obj_move() rather than assigning
         * obj_place directly: obj_move maintains holding_count, and
         * writing the array behind its back left the counter still
         * reading 7 after death. The symptom was nasty and
         * self-contradictory -- INVENTORY (which reads obj_place)
         * showed nothing, while TAKE (which checks holding_count)
         * refused everything with "you can't carry anything more",
         * leaving the player unable to pick their own lamp back up. */
        obj_move(i, (i == O_LAMP) ? R_ROAD : deathRoom);
    }
    player_room = R_BUILDING;
    old_room = R_BUILDING;
    lamp_on = 0;
    dark_warned = 0;
    describe_room(1);
}

void reset_world(void) {
    dlog_write_chk(debugOn, "reset_world %s", MAC_ARCH_STR);
    int i;

    player_room = R_ROAD;
    old_room = R_ROAD;
    game_over = 0;
    score = 0;
    moves = 0;
    deaths = 0;
    lamp_on = 0;
    lamp_turns = 330;      /* the original's lamp life */
    dark_warned = 0;
    turns_underground = 0;

    bind_vocabulary();   /* verb ids are campaign-specific */
    memset(visited, 0, sizeof(visited));
    for (i = 0; i <= ADV_OBJ_LIMIT; i++) {
        obj_place[i] = NOWHERE;
        obj_place2[i] = NOWHERE;
        obj_prop[i] = 0;
    }
    /* Real starting layout, straight from section 7 of the data file. */
    for (i = 1; i <= advent_object_count; i++) {
        if (!advent_objects[i].name) continue;
        obj_place[i]  = advent_objects[i].initLoc  > 0 ? advent_objects[i].initLoc  : NOWHERE;
        obj_place2[i] = advent_objects[i].initLoc2 > 0 ? advent_objects[i].initLoc2 : NOWHERE;
    }
    holding_count = 0;
    pending_dragon = 0;
    dflag = dkill = 0;
    look_detail = 0;
    endgame_bonus = 0;
    pending_hint = pending_hint_stage = 0;
    for (i = 0; i <= ADV_MAX_HINT; i++) { hint_taken[i] = 0; hint_timer[i] = 0; }
    closing_now = cave_closed = 0;
    clock1 = 30; clock2 = 50;
    for (i = 0; i <= ADV_NDWARVES; i++) {
        dwarf_seen[i] = 0; dwarf_oldloc[i] = 0;
    }
    dwarf_loc[1] = 19; dwarf_loc[2] = 27; dwarf_loc[3] = 33;
    dwarf_loc[4] = 44; dwarf_loc[5] = 64; dwarf_loc[6] = ADV_CHLOC;
    for (i = 0; i <= ADV_OBJ_LIMIT; i++) obj_fixed[i] = 0;
    /* fixd[] in the original: objects with a second location are
     * anchored there; those marked '*' in the data are immovable. */
    for (i = 1; i <= advent_object_count; i++) {
        if (!advent_objects[i].name) continue;
        if (advent_objects[i].immovable) obj_fixed[i] = 1;
    }

    /* The bottle starts full of water, and the water's place tracks the
     * bottle rather than being a room of its own. */
    obj_place[O_WATER] = NOWHERE;
    obj_place[O_OIL] = NOWHERE;

    /* Treasures begin at prop -1, meaning "not yet found" -- exactly as
     * init.c does it. Seeing one in a lit room flips it to 0, which is
     * what earns the 2 points for having found it. Initialising these
     * to 0 instead (as this engine previously did) silently handed the
     * player those points at the start of the game. */
    for (i = O_FIRST_TREASURE; i <= O_LAST_TREASURE; i++)
        if (i <= advent_object_count && advent_objects[i].props)
            obj_prop[i] = -1;
}


/* ==================================================================
 * SAVE AND RESTORE
 * ------------------------------------------------------------------
 * The original save.c dumps its globals as raw binary. That is not a
 * good fit here: this port runs on both 68k and PowerPC, where int
 * width and byte order differ, so a binary dump written by one build
 * would be unreadable by the other. This writes a plain "key value"
 * text file through libcommon's textfile API instead -- portable
 * between both builds, and legible if something needs debugging.
 * ================================================================== */

static void save_line(char *buf, size_t cap, const char *key, long val) {
    char tmp[64];
    sprintf(tmp, "%s %ld\n", key, val);
    if (strlen(buf) + strlen(tmp) < cap - 1) strcat(buf, tmp);
}

int adv_save_game(const char *path) {
    dlog_write_chk(debugOn, "adv_save_game %s", MAC_ARCH_STR);
    static char buf[8192];
    char tmp[64];
    int i;

    if (!path || !textfile_select(path)) return 0;
    buf[0] = '\0';

    strcat(buf, "advent-save 1\n");
    save_line(buf, sizeof(buf), "campaign", adv_campaign);
    save_line(buf, sizeof(buf), "loc", player_room);
    save_line(buf, sizeof(buf), "oldloc", old_room);
    save_line(buf, sizeof(buf), "moves", moves);
    save_line(buf, sizeof(buf), "deaths", deaths);
    save_line(buf, sizeof(buf), "lampon", lamp_on);
    save_line(buf, sizeof(buf), "lampturns", lamp_turns);
    save_line(buf, sizeof(buf), "underground", turns_underground);
    save_line(buf, sizeof(buf), "holding", holding_count);
    save_line(buf, sizeof(buf), "dflag", dflag);
    save_line(buf, sizeof(buf), "dkill", dkill);
    save_line(buf, sizeof(buf), "closingnow", closing_now);
    save_line(buf, sizeof(buf), "caveclosed", cave_closed);
    save_line(buf, sizeof(buf), "bonus", endgame_bonus);

    strcat(buf, "objects");
    for (i = 1; i <= advent_object_count; i++) {
        sprintf(tmp, " %d,%d,%d,%d",
                obj_place[i], obj_place2[i], obj_prop[i], obj_fixed[i]);
        if (strlen(buf) + strlen(tmp) < sizeof(buf) - 2) strcat(buf, tmp);
    }
    strcat(buf, "\n");

    strcat(buf, "dwarves");
    for (i = 1; i <= ADV_NDWARVES; i++) {
        sprintf(tmp, " %d,%d,%d", dwarf_loc[i], dwarf_oldloc[i], dwarf_seen[i]);
        if (strlen(buf) + strlen(tmp) < sizeof(buf) - 2) strcat(buf, tmp);
    }
    strcat(buf, "\n");

    strcat(buf, "hints");
    for (i = 0; i <= ADV_MAX_HINT; i++) {
        sprintf(tmp, " %d,%d", hint_taken[i], hint_timer[i]);
        if (strlen(buf) + strlen(tmp) < sizeof(buf) - 2) strcat(buf, tmp);
    }
    strcat(buf, "\n");

    return textfile_write(buf);
}

/* Reads "key value" pairs; unknown keys are skipped so an older save
 * still loads rather than being rejected outright. */
int adv_restore_game(const char *path) {
    dlog_write_chk(debugOn, "adv_restore_game %s", MAC_ARCH_STR);
    char *text, *line, *next;
    int i;

    if (!path || !textfile_select(path)) return 0;
    if (!textfile_exists()) return 0;
    text = textfile_read_all(NULL);
    if (!text) return 0;

    reset_world();

    line = text;
    while (line && *line) {
        char key[32];
        long v;
        next = strchr(line, '\n');
        if (next) *next++ = '\0';

        if (sscanf(line, "%31s", key) == 1) {
            if (strcmp(key, "objects") == 0) {
                char *p = line + 7;
                for (i = 1; i <= advent_object_count; i++) {
                    int a, b, c, d;
                    while (*p == ' ') p++;
                    if (sscanf(p, "%d,%d,%d,%d", &a, &b, &c, &d) != 4) break;
                    obj_place[i] = a; obj_place2[i] = b;
                    obj_prop[i] = c;  obj_fixed[i] = d;
                    while (*p && *p != ' ') p++;
                }
            } else if (strcmp(key, "dwarves") == 0) {
                char *p = line + 7;
                for (i = 1; i <= ADV_NDWARVES; i++) {
                    int a, b, c;
                    while (*p == ' ') p++;
                    if (sscanf(p, "%d,%d,%d", &a, &b, &c) != 3) break;
                    dwarf_loc[i] = a; dwarf_oldloc[i] = b; dwarf_seen[i] = c;
                    while (*p && *p != ' ') p++;
                }
            } else if (strcmp(key, "hints") == 0) {
                char *p = line + 5;
                for (i = 0; i <= ADV_MAX_HINT; i++) {
                    int a, b;
                    while (*p == ' ') p++;
                    if (sscanf(p, "%d,%d", &a, &b) != 2) break;
                    hint_taken[i] = a; hint_timer[i] = b;
                    while (*p && *p != ' ') p++;
                }
            } else if (sscanf(line, "%31s %ld", key, &v) == 2) {
                if      (!strcmp(key, "campaign")) {
                    /* selecting a campaign resets the world, so do it
                     * before any other field is applied */
                    if ((int)v != adv_campaign) adv_set_campaign((int)v);
                }
                else if (!strcmp(key, "loc"))         player_room = (int)v;
                else if (!strcmp(key, "oldloc"))      old_room = (int)v;
                else if (!strcmp(key, "moves"))       moves = (int)v;
                else if (!strcmp(key, "deaths"))      deaths = (int)v;
                else if (!strcmp(key, "lampon"))      lamp_on = (int)v;
                else if (!strcmp(key, "lampturns"))   lamp_turns = (int)v;
                else if (!strcmp(key, "underground")) turns_underground = (int)v;
                else if (!strcmp(key, "holding"))     holding_count = (int)v;
                else if (!strcmp(key, "dflag"))       dflag = (int)v;
                else if (!strcmp(key, "dkill"))       dkill = (int)v;
                else if (!strcmp(key, "closingnow"))  closing_now = (int)v;
                else if (!strcmp(key, "caveclosed"))  cave_closed = (int)v;
                else if (!strcmp(key, "bonus"))       endgame_bonus = (int)v;
            }
        }
        line = next;
    }
    free(text);
    return 1;
}


/* ------------------------------------------------------------------ */
/* "?" -- the verb list                                                */
/* ------------------------------------------------------------------ */
/* Lists what the player can DO in this campaign, with no context:
 * verbs only, no objects, no motions. See the header for why motions
 * are excluded -- the magic words are motion-class, and listing them
 * would give away puzzles. */
void adv_list_verbs(void) {
    dlog_write_chk(debugOn, "adv_list_verbs %s", MAC_ARCH_STR);
#define MAX_LIST 256
    static const char *words[MAX_LIST];
    int count = 0, i, j, col;

    /* the campaign's own action words */
    for (i = 0; i < advent_vocab_count && count < MAX_LIST; i++) {
        const char *w = advent_vocab[i].word;
        int dup = 0;
        if (!ADV_IS_ACTION(advent_vocab[i].id)) continue;
        if (!w || !w[0]) continue;
        /* FEE FIE FOE FOO FUM is an incantation, not a verb: it is the
         * same kind of spoiler as XYZZY and only happens to be filed
         * as an action rather than a motion. Excluding motions for
         * that reason and then listing this would be inconsistent. */
        if (advent_vocab[i].id == A_FEEFIE) continue;
        /* Long 751 defines purely numeric tokens as vocabulary
         * ("1208 7", "2053 22") -- puzzle-specific inputs rather than
         * general verbs. Listing them would both confuse the reader
         * and hint that particular numbers matter. */
        if (w[0] >= '0' && w[0] <= '9') continue;
        for (j = 0; j < count; j++)
            if (strcmp(words[j], w) == 0) { dup = 1; break; }
        if (!dup) words[count++] = w;
    }

    /* plus the convenience synonyms this engine adds, which are just
     * as usable and would otherwise be invisible */
    for (i = 0; i < N_SEMANTICS && count < MAX_LIST; i++) {
        const char *p = kSemantics[i].words;
        static char buf[N_SEMANTICS][96];
        int off = 0;
        while (*p && off < 90) {
            char w[16];
            int n = 0, dup = 0;
            while (*p && *p != '|' && n < 15) w[n++] = *p++;
            w[n] = '\0';
            while (*p == '|') p++;
            if (!n) continue;
            /* only offer it if it actually resolves here */
            {
                int wid = lookup_word_typed(w, WANT_VERB);
                if (wid < 0 || wid == A_FEEFIE) continue;
            }
            for (j = 0; j < count; j++)
                if (strcmp(words[j], w) == 0) { dup = 1; break; }
            if (dup || count >= MAX_LIST) continue;
            strcpy(buf[i] + off, w);
            words[count++] = buf[i] + off;
            off += n + 1;
        }
    }

    /* Collapse entries that are the same word at different lengths.
     * The classic data stores vocabulary already cut to five
     * characters, while this engine's synonyms are spelled in full, so
     * without this the list shows both "perus" and "peruse". Keep the
     * longer spelling, which is the one a player would type. */
    for (i = 0; i < count; i++) {
        for (j = i + 1; j < count; j++) {
            if (strncmp(words[i], words[j], ADV_VOCAB_TRUNC) != 0) continue;
            if (strlen(words[j]) > strlen(words[i])) words[i] = words[j];
            words[j] = words[count - 1];
            count--; j--;
        }
    }

    /* alphabetical, so it reads as a reference rather than a dump */
    for (i = 1; i < count; i++) {
        const char *k = words[i];
        j = i - 1;
        while (j >= 0 && strcmp(words[j], k) > 0) { words[j + 1] = words[j]; j--; }
        words[j + 1] = k;
    }

    adv_printf("\nActions this campaign understands (%d):\n", count);
    col = 0;
    for (i = 0; i < count; i++) {
        adv_printf("  %-12s", words[i]);
        if (++col == 4) { adv_puts(""); col = 0; }
    }
    if (col) adv_puts("");
    adv_puts("");
    adv_puts("Directions are separate: N/S/E/W/NE/NW/SE/SW, UP, DOWN, IN, OUT.");
    adv_puts("Type \"?\" any time to see this again.");
    adv_puts("");
#undef MAX_LIST
}

/* ------------------------------------------------------------------ */
/* Turn handling                                                       */
/* ------------------------------------------------------------------ */
void adv_begin_turn(void) {
    dlog_write_chk(debugOn, "adv_begin_turn %s", MAC_ARCH_STR);
    if (lamp_on) {
        lamp_turns--;
        if (lamp_turns == 30) adv_message(188);
        else if (lamp_turns <= 0) {
            lamp_on = 0; obj_prop[O_LAMP] = 0; lamp_turns = 0;
            adv_message(184);
        }
    }
    if (!room_is_lit() && !dark_warned) {
        dark_warned = 1;
        adv_message(16);   /* pitch dark warning */
    } else if (room_is_lit()) {
        dark_warned = 0;
    }
}

int adv_process_line(char *line) {
    dlog_write_chk(debugOn, "adv_process_line %s", MAC_ARCH_STR);
    int verb_id, obj_idx;

    /* "?" is a frontend-style convenience, not a game verb, so it is
     * handled before the vocabulary is consulted and does not consume
     * a turn. */
    {
        const char *q = line;
        while (*q == ' ' || *q == '\t') q++;
        if (*q == '?' ) {
            adv_list_verbs();
            return !game_over;
        }
    }

    /* A pending question is answered with a raw yes/no, before the
     * vocabulary is consulted -- "yes" is not a vocabulary word. */
    if (pending_hint) {
        hint_answer(line);
        moves++;
        return !game_over;
    }
    if (pending_dragon) {
        int yes = line_says_yes(line);
        pending_dragon = 0;
        if (yes) dragon_slain();
        else     adv_message(54);
        moves++;
        return !game_over;
    }

    if (!parse_command(line, &verb_id, &obj_idx)) return !game_over;

    /* Moving in the dark risks the pit, as in the original. */
    if (!room_is_lit() && dark_warned && ADV_IS_MOTION(verb_id) &&
        (rand() % 100) < 35) {
        player_died(NULL);
        moves++;
        return !game_over;
    }

    do_verb(verb_id, obj_idx, line);
    if (game_over) return 0;
    moves++;

    /* main.c's per-turn housekeeping: the dwarves move, then the
     * cave-closing clocks tick once every treasure has been found. */
    if (dwarves_turn()) {
        player_died(NULL);
        if (game_over) return 0;
    }
    check_hints();
    if (!cave_closed) {
        int allFound = 1, i;
        for (i = O_FIRST_TREASURE; i <= O_LAST_TREASURE; i++)
            if (i <= advent_object_count && advent_objects[i].props &&
                obj_prop[i] < 0) { allFound = 0; break; }
        if (allFound && player_room >= 15 && player_room != 33) clock1--;
        if (clock1 == 0)      begin_closing();
        else if (clock1 < 0)  clock2--;
        if (clock2 == 0)      close_cave();
    }

    if (count_treasures() == total_treasures() && player_room == R_BUILDING) {
        /* SPECIAL-CASE LOGIC: the original ends with the elaborate
         * cave-closing sequence, which lives in the game's C source
         * rather than in glorkz, so this is a simplified ending. */
        adv_puts("");
        adv_puts("You have returned every treasure to the well house.");
        adv_puts("The cave is conquered!");
        game_over = 1;
        return 0;
    }
    return !game_over;
}

/* ------------------------------------------------------------------ */
/* Framing text                                                        */
/* ------------------------------------------------------------------ */
void adv_print_banner(void) {
    dlog_write_chk(debugOn, "adv_print_banner %s", MAC_ARCH_STR);
    adv_puts("");
    adv_message(65);   /* "Welcome to Adventure!!..." */
}

void adv_print_instructions(void) {
    dlog_write_chk(debugOn, "adv_print_instructions %s", MAC_ARCH_STR);
    adv_message(1);
}

void adv_print_game_over_summary(void) {
    dlog_write_chk(debugOn, "adv_print_game_over_summary %s", MAC_ARCH_STR);
    if (game_over != 0) {
        adv_puts("");
        print_score();
    }
}
