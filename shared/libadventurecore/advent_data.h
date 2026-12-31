/*
 * advent_data.h -- GENERATED FILE, DO NOT EDIT BY HAND.
 *
 * The complete real Colossal Cave world (1977 Crowther & Woods
 * 350-point edition), extracted from tools/reference/glorkz by
 * tools/gen_world.py. Re-run that script to regenerate.
 *
 * This is the genuine article: 140 rooms, 53 objects, the real travel
 * table, the real 5-character-truncated vocabulary, and all original
 * message text -- not a reconstruction.
 *
 * NOTE: glorkz is a DATA file. It defines the world completely but
 * contains no action logic; special verb behaviour still lives in this
 * project's own code.
 */
#pragma once

/* ADV_ROOM_LIMIT sizes the engine's per-room arrays and must cover the
 * LARGEST campaign loadable at runtime (Long 751 has 304 rooms), not
 * just the built-in one. ADV_MAX_ROOM is the ACTIVE campaign's count. */
#define ADV_ROOM_LIMIT   512
#define ADV_MAX_ROOM     advent_room_count
#define ADV_BUILTIN_ROOMS 140
/* ADV_OBJ_LIMIT sizes the engine's per-object arrays and, like
 * ADV_ROOM_LIMIT, must cover the LARGEST campaign loadable at runtime
 * (McDonald 551 has 248 objects), not just the built-in one.
 * ADV_MAX_OBJ is only the BUILT-IN count -- sizing the arrays with it
 * meant every campaign with more than 100 objects wrote past the end
 * of obj_place[], obj_place2[], obj_prop[] and obj_fixed[]. */
#define ADV_OBJ_LIMIT    512
#define ADV_MAX_OBJ      100
#define ADV_LIGHTED_BIT  1   /* room cond bit 0: room is lit without a lamp */

/* Travel condition encoding -- see gen_world.py for the derivation. */
#define ADV_COND_ALWAYS(c)        ((c) == 0)
#define ADV_COND_IS_CHANCE(c)     ((c) >= 1   && (c) <= 100)
#define ADV_COND_IS_CARRY(c)      ((c) >= 101 && (c) <= 200)
#define ADV_COND_IS_PRESENT(c)    ((c) >= 201 && (c) <= 300)
#define ADV_COND_IS_PROP(c)       ((c) >  300)
#define ADV_COND_CARRY_OBJ(c)     ((c) - 100)
#define ADV_COND_PRESENT_OBJ(c)   ((c) - 200)
#define ADV_COND_PROP_OBJ(c)      ((c) % 100)
/* The travel entry is SKIPPED while the object's property equals this
 * value -- the test is "must not match", not "must match". Condition
 * 303 on the grate descent means "blocked while grate prop == 0
 * (locked)", so getting this backwards makes the grate work
 * inside-out. */
#define ADV_COND_PROP_BLOCK_VALUE(c) ((c) / 100 - 3)

/* Destination encoding. */
#define ADV_DEST_IS_ROOM(d)       ((d) <= 300)
#define ADV_DEST_IS_SPECIAL(d)    ((d) > 300 && (d) <= 500)
#define ADV_DEST_IS_MESSAGE(d)    ((d) > 500)
#define ADV_DEST_MESSAGE_NUM(d)   ((d) - 500)

typedef struct {
    const char *longDesc;    /* NULL for rooms with no long description */
    const char *shortDesc;   /* NULL -> fall back to longDesc */
    unsigned short cond;     /* bit flags; bit 0 = lighted */
} AdvRoom;

typedef struct {
    short from, motion, dest, cond;
} AdvTravel;

typedef struct {
    const char *word;        /* already truncated to 5 chars, lowercase */
    short id;
} AdvVocab;

typedef struct {
    const char *name;        /* inventory name */
    short immovable;         /* marked '*' in the data */
    short initLoc, initLoc2; /* -1 when unused */
    const char * const *props;  /* property-state descriptions */
    short propCount;
} AdvObject;

typedef struct {
    long threshold;
    const char *text;
} AdvClass;

/* Section 11. `turns` is how long you must loiter in a hint room
 * before it is offered; `cost` is deducted from your score if taken;
 * `question` and `answer` are message numbers. */
typedef struct {
    short number, turns, cost, question, answer;
} AdvHint;

/* These point at the ACTIVE campaign's tables: initially the built-in
 * Woods 350 data, repointed when a campaign is loaded from disk, so
 * every call site in the engine keeps working unchanged. */
extern const AdvRoom     *advent_rooms;
extern int                advent_room_count;
extern const AdvTravel   *advent_travel;
extern int                advent_travel_count;
extern const AdvVocab    *advent_vocab;
extern int                advent_vocab_count;
extern const AdvObject   *advent_objects;
extern int                advent_object_count;
extern const char * const *advent_messages;
extern int                advent_message_count;
extern const AdvClass    *advent_classes;
extern int                advent_class_count;

/* The compiled-in Woods 350 tables: default campaign and fallback. */
extern const AdvRoom      builtin_rooms[];
extern const AdvTravel    builtin_travel[];
extern const AdvVocab     builtin_vocab[];
extern const AdvObject    builtin_objects[];
extern const char * const builtin_messages[];
extern const AdvClass     builtin_classes[];
extern const AdvHint      builtin_hints[];
extern const int builtin_room_count, builtin_travel_count, builtin_vocab_count;
extern const int builtin_object_count, builtin_message_count;
extern const int builtin_class_count, builtin_hint_count;

/* Aim the active tables back at the compiled-in campaign. */
void adv_use_builtin_world(void);
extern const AdvHint     *advent_hints;
extern int                advent_hint_count;
/* A room offers hint N when bit N of its cond word is set (N >= 4). */
#define ADV_HINT_BIT(n)  (1 << (n))

/* Vocabulary id ranges (standard Adventure convention). */
#define ADV_IS_MOTION(id)  ((id) < 1000)
#define ADV_IS_OBJECT(id)  ((id) >= 1000 && (id) < 2000)
#define ADV_IS_ACTION(id)  ((id) >= 2000 && (id) < 3000)
#define ADV_IS_SPECIAL(id) ((id) >= 3000)
#define ADV_OBJECT_NUM(id) ((id) - 1000)
#define ADV_VOCAB_TRUNC    5

/* --- real action-word ids (vocabulary 2000-range) --- */
#define A_TAKE       2001
#define A_DROP       2002
#define A_SAY        2003
#define A_OPEN       2004
#define A_NOTHING    2005
#define A_CLOSE      2006
#define A_ON         2007
#define A_OFF        2008
#define A_WAVE       2009
#define A_CALM       2010
#define A_GO         2011
#define A_KILL       2012
#define A_POUR       2013
#define A_EAT        2014
#define A_DRINK      2015
#define A_RUB        2016
#define A_THROW      2017
#define A_QUIT       2018
#define A_FIND       2019
#define A_INVENTORY  2020
#define A_FEED       2021
#define A_FILL       2022
#define A_BLAST      2023
#define A_SCORE      2024
#define A_FEEFIE     2025
#define A_BRIEF      2026
#define A_READ       2027
#define A_BREAK      2028
#define A_WAKE       2029
#define A_SUSPEND    2030
#define A_HOURS      2031
