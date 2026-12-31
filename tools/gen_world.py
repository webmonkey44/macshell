#!/usr/bin/env python3
"""
gen_world.py -- emit the COMPLETE real Colossal Cave world as C tables.

INPUT   tools/reference/glorkz   (1977 Woods 350-point data, BSD/Gillogly)
OUTPUT  shared/libadventurecore/advent_data.h
        shared/libadventurecore/advent_data.c

This replaces the port's hand-written 63-room reconstruction with the
original's real 140-room world: every room description, the full travel
table, the real vocabulary, all 55 objects (including all 15 treasures),
every message, and the scoring thresholds -- all straight from the data
file.

WHAT glorkz DOES AND DOES NOT CONTAIN
-------------------------------------
It is a DATA file. It fully specifies the world: rooms, connections,
objects, vocabulary, messages, scoring. It does NOT contain the game's
action logic -- the code deciding that the bird flees from the rod, or
that the dragon can be killed bare-handed, lives in the accompanying C
source (main.c/subr.c etc. in bsd-games' adventure/). So this generator
makes the WORLD exactly consistent with the original; the special-case
verb behaviours still live in this project's own verbs code.

TRAVEL TABLE ENCODING (verified against the actual data, not assumed)
---------------------------------------------------------------------
Each entry's second field M packs a destination and a condition:
    dest = M % 1000        cond = M / 1000
  cond   0        always
  cond   1..100   that percentage chance
  cond 101..200   only while carrying object (cond-100)
  cond 201..300   only if object (cond-200) is present
  cond >300       BLOCKED while object (cond%100) has property
                  (cond/100 - 3); i.e. the property must NOT match
  dest  <=300     an ordinary room
  dest  301..500  special motion handling
  dest  >500      print message (dest-500) and stay put
"""

import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GLORKZ = os.path.join(HERE, 'reference', 'glorkz')
OUT_H = os.path.join(ROOT, 'shared', 'libadventurecore', 'advent_data.h')
OUT_C = os.path.join(ROOT, 'shared', 'libadventurecore', 'advent_data.c')

MAX_ROOM = 140
MAX_OBJ = 100


def parse_sections(path):
    secs, cur, num = {}, [], None
    for ln in open(path, errors='replace').read().split('\n'):
        s = ln.strip()
        first = s.split('\t')[0].split()[0] if s else ''
        # terminator is sometimes labelled, e.g. "-1\tEnd"
        if first == '-1' or (s.isdigit() and s == first):
            if first == '-1':
                if num is not None:
                    secs[num] = cur
                cur, num = [], None
            else:
                if num is not None:
                    secs[num] = cur
                num, cur = int(s), []
            continue
        if num is not None:
            cur.append(ln)
    if num is not None and num not in secs:
        secs[num] = cur
    return secs


def cstr(s):
    """C string literal, with real newlines turned into \\n escapes."""
    out = s.replace('\\', '\\\\').replace('"', '\\"')
    out = out.replace('\t', ' ').replace('\n', '\\n')
    return '"%s"' % out


def grouped_text(sec):
    """Sections 1/2/6: 'id<TAB>text', continuation lines repeat the id."""
    items = {}
    for ln in sec:
        if not ln.strip():
            continue
        parts = ln.split('\t', 1)
        if len(parts) < 2:
            parts = ln.split(None, 1)
        if len(parts) < 2:
            continue
        key, text = parts[0].strip(), parts[1].rstrip()
        if not key.lstrip('-').isdigit():
            continue
        items.setdefault(int(key), []).append(text)
    return {k: '\n'.join(v) for k, v in items.items()}


def parse_objects(sec):
    """Section 5: 'n<TAB>Name' then property lines 'NNN<TAB>description'.

    A property's text can span several lines, and continuation lines
    REPEAT THE SAME KEY (the stone tablet's two lines are both '000').
    So group by key rather than treating each line as its own property
    -- doing the latter silently gave the dragon 4 states instead of 3.
    The key is the property value times 100 ('000'->0, '100'->1, ...).
    """
    objs, cur, last_idx = {}, None, None
    for ln in sec:
        if not ln.strip():
            continue
        parts = ln.split('\t', 1)
        if len(parts) < 2:
            parts = ln.split(None, 1)
        if len(parts) < 2:
            continue
        key, text = parts[0].strip(), parts[1].rstrip()
        if not key.lstrip('-').isdigit():
            continue

        if len(key) == 3:                       # zero-padded -> property state
            if cur is None:
                continue
            idx = int(key) // 100
            props = objs[cur]['props']
            while len(props) <= idx:
                props.append('')
            if idx == last_idx and props[idx]:
                props[idx] += '\n' + text      # continuation of the same state
            else:
                props[idx] = text
            last_idx = idx
        else:                                   # new object
            cur, last_idx = int(key), None
            name = text
            objs[cur] = {'name': name.lstrip('*'),
                         'immovable': name.startswith('*'),
                         'props': []}
    return objs


def main():
    if not os.path.exists(GLORKZ):
        sys.exit('error: %s not found' % GLORKZ)
    secs = parse_sections(GLORKZ)

    long_desc = grouped_text(secs[1])
    short_desc = grouped_text(secs[2])
    messages = grouped_text(secs[6])
    objects = parse_objects(secs[5])

    # section 7: initial object locations
    obj_loc = {}
    for ln in secs[7]:
        t = ln.replace('\t', ' ').split()
        if t and t[0].isdigit():
            obj_loc[int(t[0])] = [int(x) for x in t[1:] if x.lstrip('-').isdigit()]

    # section 3: travel table
    travel = []
    for ln in secs[3]:
        t = ln.replace('\t', ' ').split()
        if len(t) >= 3 and t[0].isdigit() and t[1].lstrip('-').isdigit():
            frm, m = int(t[0]), int(t[1])
            dest, cond = m % 1000, m // 1000
            for mo in t[2:]:
                if mo.lstrip('-').isdigit():
                    travel.append((frm, int(mo), dest, cond))

    # section 4: vocabulary (already 5-char truncated in the file)
    vocab = []
    for ln in secs[4]:
        t = ln.replace('\t', ' ').split()
        if len(t) >= 2 and t[0].lstrip('-').isdigit():
            vocab.append((t[1].lower(), int(t[0])))

    # section 9: room condition bits; bit 0 (K==0) marks lighted rooms
    cond_bits = {}
    for ln in secs[9]:
        t = ln.replace('\t', ' ').split()
        if len(t) >= 2 and all(x.lstrip('-').isdigit() for x in t):
            k = int(t[0])
            for r in t[1:]:
                cond_bits[int(r)] = cond_bits.get(int(r), 0) | (1 << k)

    # section 11: hints -- number, turn threshold, cost, question msg, answer msg
    hints = []
    for ln in secs.get(11, []):
        t = ln.replace('\t', ' ').split()
        if len(t) >= 5 and all(x.lstrip('-').isdigit() for x in t[:5]):
            hints.append(tuple(int(x) for x in t[:5]))

    # section 10: score class thresholds
    classes = []
    for ln in secs[10]:
        parts = ln.split('\t', 1)
        if len(parts) < 2:
            parts = ln.split(None, 1)
        if len(parts) == 2 and parts[0].strip().isdigit():
            classes.append((int(parts[0].strip()), parts[1].rstrip()))

    # Action-word ids, emitted as macros so engine code can never drift
    # from the real vocabulary (hand-copying these got several wrong).
    pretty = {
        'carry': 'TAKE', 'drop': 'DROP', 'say': 'SAY', 'unloc': 'OPEN',
        'nothi': 'NOTHING', 'lock': 'CLOSE', 'light': 'ON', 'extin': 'OFF',
        'wave': 'WAVE', 'calm': 'CALM', 'walk': 'GO', 'attac': 'KILL',
        'pour': 'POUR', 'eat': 'EAT', 'drink': 'DRINK', 'rub': 'RUB',
        'throw': 'THROW', 'quit': 'QUIT', 'find': 'FIND', 'inven': 'INVENTORY',
        'feed': 'FEED', 'fill': 'FILL', 'blast': 'BLAST', 'score': 'SCORE',
        'fee': 'FEEFIE', 'brief': 'BRIEF', 'read': 'READ', 'break': 'BREAK',
        'wake': 'WAKE', 'suspe': 'SUSPEND', 'hours': 'HOURS',
    }
    lines_out = ['', '/* --- real action-word ids (vocabulary 2000-range) --- */']
    seen = set()
    for w, i in vocab:
        if 2000 <= i < 3000 and i not in seen and w in pretty:
            seen.add(i)
            lines_out.append('#define A_%-10s %d' % (pretty[w], i))
    action_macros = '\n'.join(lines_out) + '\n'

    # ---------------- header ----------------
    with open(OUT_H, 'w') as f:
        f.write('''/*
 * advent_data.h -- GENERATED FILE, DO NOT EDIT BY HAND.
 *
 * The complete real Colossal Cave world (1977 Crowther & Woods
 * 350-point edition), extracted from tools/reference/glorkz by
 * tools/gen_world.py. Re-run that script to regenerate.
 *
 * This is the genuine article: %d rooms, %d objects, the real travel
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
#define ADV_BUILTIN_ROOMS %d
/* ADV_OBJ_LIMIT sizes the engine's per-object arrays and, like
 * ADV_ROOM_LIMIT, must cover the LARGEST campaign loadable at runtime
 * (McDonald 551 has 248 objects), not just the built-in one.
 * ADV_MAX_OBJ is only the BUILT-IN count -- sizing the arrays with it
 * meant every campaign with more than 100 objects wrote past the end
 * of obj_place[], obj_place2[], obj_prop[] and obj_fixed[]. */
#define ADV_OBJ_LIMIT    512
#define ADV_MAX_OBJ      %d
#define ADV_LIGHTED_BIT  1   /* room cond bit 0: room is lit without a lamp */

/* Travel condition encoding -- see gen_world.py for the derivation. */
#define ADV_COND_ALWAYS(c)        ((c) == 0)
#define ADV_COND_IS_CHANCE(c)     ((c) >= 1   && (c) <= 100)
#define ADV_COND_IS_CARRY(c)      ((c) >= 101 && (c) <= 200)
#define ADV_COND_IS_PRESENT(c)    ((c) >= 201 && (c) <= 300)
#define ADV_COND_IS_PROP(c)       ((c) >  300)
#define ADV_COND_CARRY_OBJ(c)     ((c) - 100)
#define ADV_COND_PRESENT_OBJ(c)   ((c) - 200)
#define ADV_COND_PROP_OBJ(c)      ((c) %% 100)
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
%s''' % (MAX_ROOM, len(objects), MAX_ROOM, MAX_OBJ, action_macros))

    # ---------------- body ----------------
    with open(OUT_C, 'w') as f:
        f.write('/* advent_data.c -- GENERATED FILE, DO NOT EDIT BY HAND.\n'
                ' * Generated from tools/reference/glorkz by tools/gen_world.py.\n */\n\n')
        f.write('#include "advent_data.h"\n#include <stddef.h>\n\n')

        # object property strings
        for n in sorted(objects):
            props = objects[n]['props']
            if props:
                f.write('static const char * const obj%d_props[] = {\n' % n)
                for p in props:
                    f.write('    %s,\n' % cstr(p))
                f.write('};\n')
        f.write('\n')

        f.write('const AdvRoom builtin_rooms[] = {\n')
        f.write('    { NULL, NULL, 0 },   /* room 0 unused */\n')
        for r in range(1, MAX_ROOM + 1):
            ld = cstr(long_desc[r]) if r in long_desc else 'NULL'
            sd = cstr(short_desc[r]) if r in short_desc else 'NULL'
            f.write('    { %s, %s, %d },\n' % (ld, sd, cond_bits.get(r, 0)))
        f.write('};\n\n')

        f.write('const AdvTravel builtin_travel[] = {\n')
        for (frm, mo, dest, cond) in travel:
            f.write('    { %3d, %3d, %3d, %3d },\n' % (frm, mo, dest, cond))
        f.write('};\n')
        f.write('const int builtin_travel_count = %d;\n\n' % len(travel))

        f.write('const AdvVocab builtin_vocab[] = {\n')
        for w, i in vocab:
            f.write('    { %s, %d },\n' % (cstr(w), i))
        f.write('};\n')
        f.write('const int builtin_vocab_count = %d;\n\n' % len(vocab))

        f.write('const AdvObject builtin_objects[] = {\n')
        f.write('    { NULL, 0, -1, -1, NULL, 0 },   /* object 0 unused */\n')
        maxobj = max(objects) if objects else 0
        for n in range(1, maxobj + 1):
            if n not in objects:
                f.write('    { NULL, 0, -1, -1, NULL, 0 },\n')
                continue
            o = objects[n]
            locs = obj_loc.get(n, [])
            l1 = locs[0] if len(locs) > 0 else -1
            l2 = locs[1] if len(locs) > 1 else -1
            props = 'obj%d_props' % n if o['props'] else 'NULL'
            f.write('    { %s, %d, %d, %d, %s, %d },\n' %
                    (cstr(o['name']), 1 if o['immovable'] else 0,
                     l1, l2, props, len(o['props'])))
        f.write('};\n')
        f.write('const int builtin_object_count = %d;\n\n' % maxobj)

        maxmsg = max(messages) if messages else 0
        f.write('const char * const builtin_messages[] = {\n')
        for i in range(maxmsg + 1):
            f.write('    %s,\n' % (cstr(messages[i]) if i in messages else 'NULL'))
        f.write('};\n')
        f.write('const int builtin_message_count = %d;\n\n' % (maxmsg + 1))

        f.write('const AdvClass builtin_classes[] = {\n')
        for th, txt in classes:
            f.write('    { %dL, %s },\n' % (th, cstr(txt)))
        f.write('};\n')
        f.write('const int builtin_class_count = %d;\n\n' % len(classes))

        f.write('const AdvHint builtin_hints[] = {\n')
        for h in hints:
            f.write('    { %d, %d, %d, %d, %d },\n' % h)
        f.write('};\n')
        f.write('const int builtin_hint_count = %d;\n' % len(hints))
        f.write('const int builtin_room_count = %d;\n\n' % MAX_ROOM)

        # the active-campaign pointers, aimed at the built-in tables
        f.write('/* Active campaign tables. adv_use_builtin_world() aims these at\n')
        f.write(' * the compiled-in data; the runtime loader repoints them. */\n')
        f.write('const AdvRoom    *advent_rooms      = builtin_rooms;\n')
        f.write('int               advent_room_count = %d;\n' % MAX_ROOM)
        f.write('const AdvTravel  *advent_travel     = builtin_travel;\n')
        f.write('int               advent_travel_count = %d;\n' % len(travel))
        f.write('const AdvVocab   *advent_vocab      = builtin_vocab;\n')
        f.write('int               advent_vocab_count = %d;\n' % len(vocab))
        f.write('const AdvObject  *advent_objects    = builtin_objects;\n')
        f.write('int               advent_object_count = %d;\n' % maxobj)
        f.write('const char * const *advent_messages = builtin_messages;\n')
        f.write('int               advent_message_count = %d;\n' % (maxmsg + 1))
        f.write('const AdvClass   *advent_classes    = builtin_classes;\n')
        f.write('int               advent_class_count = %d;\n' % len(classes))
        f.write('const AdvHint    *advent_hints      = builtin_hints;\n')
        f.write('int               advent_hint_count = %d;\n\n' % len(hints))
        f.write('void adv_use_builtin_world(void) {\n')
        f.write('    advent_rooms = builtin_rooms;      advent_room_count = builtin_room_count;\n')
        f.write('    advent_travel = builtin_travel;    advent_travel_count = builtin_travel_count;\n')
        f.write('    advent_vocab = builtin_vocab;      advent_vocab_count = builtin_vocab_count;\n')
        f.write('    advent_objects = builtin_objects;  advent_object_count = builtin_object_count;\n')
        f.write('    advent_messages = builtin_messages;advent_message_count = builtin_message_count;\n')
        f.write('    advent_classes = builtin_classes;  advent_class_count = builtin_class_count;\n')
        f.write('    advent_hints = builtin_hints;      advent_hint_count = builtin_hint_count;\n')
        f.write('}\n')

    treasures = [n for n in objects if 50 <= n <= 64]
    print('wrote %s' % os.path.relpath(OUT_H, ROOT))
    print('wrote %s' % os.path.relpath(OUT_C, ROOT))
    print('\n--- world summary ---')
    print('rooms with long desc : %d' % len(long_desc))
    print('rooms with short desc: %d' % len(short_desc))
    print('travel entries       : %d' % len(travel))
    print('vocabulary words     : %d' % len(vocab))
    print('objects              : %d  (treasures 50-64: %d)' % (len(objects), len(treasures)))
    print('messages             : %d' % len(messages))
    print('score classes        : %d' % len(classes))
    print('hints                : %d' % len(hints))
    print('lighted rooms        : %d' % sum(1 for r, c in cond_bits.items() if c & 1))
    print('generated .c size    : %d KB' % (os.path.getsize(OUT_C) // 1024))


if __name__ == '__main__':
    main()
