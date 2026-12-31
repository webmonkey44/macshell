#!/usr/bin/env python3
"""
gen_campaign2.py -- emit a SECOND campaign as a delta against the first.

The point of this generator is resource economy. The Mac builds run in a
768K partition and campaign 1's world tables already occupy ~62K. Naively
compiling a second campaign's tables would double that for no benefit
when the two worlds are mostly identical.

So this diffs the two data files and emits ONLY what actually differs,
plus any extra vocabulary the campaign adds. Everything identical is
shared by pointer with campaign 1 at runtime.

  INPUT   tools/reference/glorkz              (campaign 1, Gillogly BSD)
          tools/reference/adv-netbsd/glorkz   (campaign 2, NetBSD revision)
  OUTPUT  shared/libadventurecore/advent_campaign2.h
          shared/libadventurecore/advent_campaign2.c

HONEST NOTE ON THESE TWO PARTICULAR FILES
-----------------------------------------
The NetBSD revision is the SAME 350-point Adventure as the Gillogly one,
not a different scenario. Their data differs in three lines -- all
cosmetic capitalisation of compass directions -- and their vocabularies
are byte-identical. The accompanying C sources differ only by
reformatting (K&R to ANSI, KNF style, licence clause renumbering).

So the delta this produces is genuinely tiny, which demonstrates the
mechanism working as intended, but a player would not notice the
difference between the two campaigns beyond three capitalised
directions and whatever extra keywords are configured below. The value
here is the campaign infrastructure: drop a genuinely different data
file in and the same machinery carries it.
"""

import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BASE = os.path.join(HERE, 'reference', 'glorkz')
ALT = os.path.join(HERE, 'reference', 'adv-netbsd', 'glorkz')
OUT_H = os.path.join(ROOT, 'shared', 'libadventurecore', 'advent_campaign2.h')
OUT_C = os.path.join(ROOT, 'shared', 'libadventurecore', 'advent_campaign2.c')

CAMPAIGN2_NAME = "Colossal Cave (NetBSD revision)"

# Extra vocabulary for campaign 2. The data file supplies none, so these
# are additions: convenience synonyms for words the shared vocabulary
# already knows. Each entry is (new-word, existing-word-to-copy-the-id-from)
# and the id is RESOLVED FROM THE DATA rather than written by hand --
# hand-writing them got several wrong (ne is 47, not 43; 43 is east).
# Any word that already exists in the shared vocabulary is skipped, since
# adding it would be dead weight.
EXTRA_KEYWORD_SYNONYMS = [
    ("grab",  "carry"),   # TAKE
    ("stash", "drop"),    # DROP
    ("exits", "look"),    # LOOK
    ("toss",  "throw"),   # THROW
    ("bash",  "break"),   # BREAK
    ("mount", "climb"),   # CLIMB
    ("depart","out"),     # OUT
    ("wield", "attac"),   # ATTACK
]


def parse_sections(path):
    secs, cur, num = {}, [], None
    for ln in open(path, errors='replace').read().split('\n'):
        s = ln.strip()
        first = s.split('\t')[0].split()[0] if s else ''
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


def grouped(sec):
    items = {}
    for ln in sec:
        if not ln.strip():
            continue
        parts = ln.split('\t', 1)
        if len(parts) < 2:
            parts = ln.split(None, 1)
        if len(parts) < 2:
            continue
        k, t = parts[0].strip(), parts[1].rstrip()
        if not k.lstrip('-').isdigit():
            continue
        items.setdefault(int(k), []).append(t)
    return {k: '\n'.join(v) for k, v in items.items()}


def cstr(s):
    return '"%s"' % (s.replace('\\', '\\\\').replace('"', '\\"')
                      .replace('\t', ' ').replace('\n', '\\n'))


def main():
    for p in (BASE, ALT):
        if not os.path.exists(p):
            sys.exit('error: %s not found' % p)

    a, b = parse_sections(BASE), parse_sections(ALT)

    # Which of the shared tables actually differ?
    diffs = {}
    for sec, label in ((1, 'long room descriptions'),
                       (2, 'short room descriptions'),
                       (5, 'object descriptions'),
                       (6, 'messages')):
        ga, gb = grouped(a.get(sec, [])), grouped(b.get(sec, []))
        changed = {k: gb[k] for k in gb if ga.get(k) != gb[k]}
        diffs[sec] = changed
        print('section %-2d (%-24s): %d changed' % (sec, label, len(changed)))

    vocab_same = a.get(4, []) == b.get(4, [])
    travel_same = a.get(3, []) == b.get(3, [])
    print('vocabulary identical : %s' % vocab_same)
    print('travel table identical: %s' % travel_same)

    room_over = diffs[1]

    # Resolve the extra keywords against the shared vocabulary.
    shared_vocab = {}
    for ln in a.get(4, []):
        t = ln.replace('\t', ' ').split()
        if len(t) >= 2 and t[0].lstrip('-').isdigit():
            shared_vocab.setdefault(t[1].lower(), int(t[0]))

    extras, skipped = [], []
    for new_word, model in EXTRA_KEYWORD_SYNONYMS:
        w = new_word[:5].lower()
        if w in shared_vocab:
            skipped.append((w, 'already in the shared vocabulary'))
            continue
        if model not in shared_vocab:
            skipped.append((w, 'model word %r not found' % model))
            continue
        extras.append((w, shared_vocab[model], model))
    print()
    for w, i, m in extras:
        print('extra keyword %-6s -> %-5d (synonym of %r)' % (w, i, m))
    for w, why in skipped:
        print('skipped       %-6s    (%s)' % (w, why))

    with open(OUT_H, 'w') as f:
        f.write('''/*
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
''')

    with open(OUT_C, 'w') as f:
        f.write('/* advent_campaign2.c -- GENERATED FILE, DO NOT EDIT BY HAND.\n'
                ' * Generated by tools/gen_campaign2.py.\n */\n\n')
        f.write('#include "advent_campaign2.h"\n\n')
        f.write('const char * const campaign2_name = %s;\n\n' % cstr(CAMPAIGN2_NAME))

        f.write('/* Rooms whose description differs from campaign 1. */\n')
        f.write('const AdvRoomOverride campaign2_rooms[] = {\n')
        for r in sorted(room_over):
            f.write('    { %d, %s },\n' % (r, cstr(room_over[r])))
        if not room_over:
            f.write('    { 0, 0 },\n')
        f.write('};\n')
        f.write('const int campaign2_room_count = %d;\n\n' % len(room_over))

        f.write('/* Vocabulary this campaign adds on top of the shared table. */\n')
        f.write('const AdvExtraWord campaign2_words[] = {\n')
        for w, i, m in extras:
            f.write('    { %s, %d },   /* synonym of %s */\n' % (cstr(w), i, m))
        f.write('};\n')
        f.write('const int campaign2_word_count = %d;\n' % len(extras))

    print('\nwrote %s' % os.path.relpath(OUT_H, ROOT))
    print('wrote %s' % os.path.relpath(OUT_C, ROOT))
    print('delta size: %d bytes (campaign 1 tables are ~62K, all shared)'
          % os.path.getsize(OUT_C))


if __name__ == '__main__':
    main()
