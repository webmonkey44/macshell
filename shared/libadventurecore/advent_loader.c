/*
 * advent_loader.c -- see advent_loader.h.
 *
 * Parses the standard 12-section advent.dat format. This mirrors
 * tools/gen_world.py, which does the same job offline for the built-in
 * campaign; the two must agree, so the section semantics are documented
 * identically in both.
 *
 *   1 long room descriptions      7 object initial locations
 *   2 short room descriptions     8 action-verb default messages
 *   3 travel table                9 room condition bits
 *   4 vocabulary (5-char trunc)  10 class/score thresholds
 *   5 object descriptions        11 hints
 *   6 arbitrary messages         12 magic messages
 */

#include "advent_loader.h"
#include "debuglog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef MAC_PORT
#include "mac_compat.h"
#endif

extern int debugOn;

/* Everything a loaded world owns, so it can be freed in one go. */
typedef struct {
    char       *text;        /* one block holding every string */
    AdvRoom    *rooms;
    AdvTravel  *travel;
    AdvVocab   *vocab;
    AdvObject  *objects;
    const char **messages;
    AdvClass   *classes;
    AdvHint    *hints;
    const char **propPool;   /* property-state pointers for objects */
    int roomCount, travelCount, vocabCount, objectCount;
    int messageCount, classCount, hintCount;
} LoadedWorld;

static LoadedWorld *gLoaded;
static const char *gError;

/* Defined below, but detect_dialect() needs it. */
static int section_marker(const char *line, int *num);

/* ------------------------------------------------------------------
 * DIALECTS
 * ------------------------------------------------------------------
 * Two layouts exist in the wild:
 *
 *   CLASSIC   (Woods 350/430, Gillogly, NetBSD)
 *       section 3 = travel table, numeric:  from  dest  motion...
 *       section 4 = vocabulary:             id    WORD
 *       object property keys are 3 digits   (000, 100, 200)
 *
 *   SYMBOLIC  (McDonald 551, Long 751)
 *       section 3 = vocabulary:             id    WORD
 *       section 4 = travel table, symbolic: from  dest  WORD WORD...
 *       object property keys are 4 digits   (0000, 1000, 2000)
 *       section 7 carries extra fields, of which the 4th is a
 *       weight/size where 0 means the object is fixed in place
 *
 * The id conventions are the same in both (<1000 motion, 1000+ object,
 * 2000+ action), so once the travel words are resolved against the
 * vocabulary the engine cannot tell the difference.
 *
 * Detection: look at the second token of section 3's first data line.
 * A number means classic (it is a destination); a word means symbolic
 * (it is a vocabulary entry).
 */
#define DIALECT_CLASSIC  0
#define DIALECT_SYMBOLIC 1

static int gDialect;

/* Logical section numbers, after the 3/4 swap is accounted for. */
#define LSEC_TRAVEL 3
#define LSEC_VOCAB  4

static int logical_section(int raw) {
    if (gDialect == DIALECT_SYMBOLIC) {
        if (raw == 3) return LSEC_VOCAB;
        if (raw == 4) return LSEC_TRAVEL;
    }
    return raw;
}

/* Resolves a symbolic travel word against the vocabulary parsed so far.
 * The file lists vocabulary (section 3) before travel (section 4), so
 * by the time travel is read every word is known. Words are compared
 * case-insensitively and only on the first 5 characters, matching the
 * truncation the vocabulary itself uses. */
static int resolve_word(const AdvVocab *vocab, int count, const char *w) {
    char t[8];
    int i = 0;
    while (w[i] && w[i] != ' ' && w[i] != '\t' && w[i] != '\r' && i < 5) {
        t[i] = (w[i] >= 'A' && w[i] <= 'Z') ? (char)(w[i] - 'A' + 'a') : w[i];
        i++;
    }
    t[i] = '\0';
    for (i = 0; i < count; i++)
        if (strcmp(vocab[i].word, t) == 0) return vocab[i].id;
    return -1;
}

/* Detects the dialect from the raw text. */
static int detect_dialect(const char *text) {
    const char *p = text;
    int section = 0;
    while (*p) {
        const char *eol = strchr(p, '\n');
        int len = eol ? (int)(eol - p) : (int)strlen(p);
        char line[256];
        if (len > 255) len = 255;
        memcpy(line, p, (size_t)len); line[len] = '\0';
        {
            int sec;
            if (section_marker(line, &sec)) {
                section = (sec == -1) ? 0 : sec;
            } else if (section == 3 && line[0]) {
                /* first data line of section 3 */
                const char *q = line;
                while (*q && *q != ' ' && *q != '\t') q++;
                while (*q == ' ' || *q == '\t') q++;
                if (*q >= '0' && *q <= '9') return DIALECT_CLASSIC;
                if (*q) return DIALECT_SYMBOLIC;
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    return DIALECT_CLASSIC;
}

const char *adv_load_error(void) { return gError; }
int adv_world_is_loaded(void)    { return gLoaded != NULL; }

static void free_world(LoadedWorld *w) {
    if (!w) return;
    if (w->text)     free(w->text);
    if (w->rooms)    free(w->rooms);
    if (w->travel)   free(w->travel);
    if (w->vocab)    free(w->vocab);
    if (w->objects)  free(w->objects);
    if (w->messages) free((void *)w->messages);
    if (w->classes)  free(w->classes);
    if (w->hints)    free(w->hints);
    if (w->propPool) free((void *)w->propPool);
    free(w);
}

void adv_unload_world(void) {
    dlog_write_chk(debugOn, "adv_unload_world %s", MAC_ARCH_STR);
    if (gLoaded) { free_world(gLoaded); gLoaded = NULL; }
    adv_use_builtin_world();
}

/* ------------------------------------------------------------------ */
/* Parsing helpers                                                     */
/* ------------------------------------------------------------------ */
/* A line beginning a new section is a bare number; the terminator is a
 * first token of "-1", which in some files carries a trailing label
 * ("-1<TAB>End"), so only the first token is tested. */
static int section_marker(const char *line, int *num) {
    const char *p = line;
    char tok[16];
    int i = 0;
    while (*p == ' ' || *p == '\t') p++;
    while (p[i] && p[i] != ' ' && p[i] != '\t' && p[i] != '\r' && i < 15) {
        tok[i] = p[i]; i++;
    }
    tok[i] = '\0';
    if (i == 0) return 0;
    if (strcmp(tok, "-1") == 0) { *num = -1; return 1; }
    /* A section header is a bare number ALONE on the line.
     *
     * Note for anyone tempted to "clean up" data text in the buffer
     * before parsing: don't. Blanking Long 751's ">$<" paragraph
     * separators here turned lines like "31    >$<" into "31    ",
     * which this function then read as a section header, silently
     * truncating the world from 304 rooms to 30 with no error at all.
     * Presentation fixes belong at OUTPUT time, not in the buffer. */
    {
        const char *q = p + i;
        while (*q == ' ' || *q == '\t' || *q == '\r') q++;
        if (*q != '\0') return 0;
    }
    for (i = 0; tok[i]; i++)
        if (tok[i] < '0' || tok[i] > '9') return 0;
    *num = atoi(tok);
    return 1;
}

static char *read_file(const char *path, long *outLen) {
    FILE *fp = fopen(path, "r");
    char *buf;
    long len;
    if (!fp) { gError = "cannot open the campaign file"; return NULL; }
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); gError = "unreadable"; return NULL; }
    len = ftell(fp);
    if (len <= 0 || len > 1024L * 1024L) {
        fclose(fp); gError = "campaign file is empty or implausibly large"; return NULL;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)len + 1);
    if (!buf) { fclose(fp); gError = "out of memory reading the campaign"; return NULL; }
    len = (long)fread(buf, 1, (size_t)len, fp);
    fclose(fp);
    buf[len] = '\0';
    if (outLen) *outLen = len;
    return buf;
}

/* Splits "id<TAB>text"; returns the id, or -1 if the line has none. */
static int split_id(char *line, char **textOut) {
    char *p = line, *t;
    int id;
    while (*p == ' ') p++;
    t = p;
    while (*t && *t != '\t' && *t != ' ') t++;
    if (!*t) return -1;
    *t = '\0';
    id = atoi(p);
    if (p[0] < '0' || p[0] > '9') {
        if (!(p[0] == '-' && p[1] >= '0' && p[1] <= '9')) return -1;
    }
    t++;
    while (*t == ' ' || *t == '\t') t++;
    *textOut = t;
    return id;
}


/* Appends a continuation line to text already stored.
 *
 * The buffer looks like  [stored text]\0[id]\0[continuation]
 * because split_id() terminated the id field. Simply overwriting the
 * first NUL with a newline would splice the id INTO the description
 * ("...brick building.\n1\nAround you is a forest."), which is exactly
 * what an earlier version of this loader did. So close the gap by
 * moving the continuation text up against the newline. The move is
 * always backwards within the same buffer, so memmove is safe. */
static void append_continuation(const char **slot, char *cont) {
    char *prev = (char *)*slot;
    char *end;
    if (!prev) { *slot = cont; return; }
    end = prev + strlen(prev);
    *end = '\n';
    memmove(end + 1, cont, strlen(cont) + 1);
}

int adv_load_world(const char *path) {
    dlog_write_chk(debugOn, "adv_load_world %s", MAC_ARCH_STR);
    LoadedWorld *w;
    char *text, *line, *next;
    int section = 0, i;
    int maxRoom = 0, maxObj = 0, maxMsg = 0;
    long len;

    gError = NULL;
    text = read_file(path, &len);
    if (!text) return 0;

    w = (LoadedWorld *)calloc(1, sizeof(LoadedWorld));
    if (!w) { free(text); gError = "out of memory"; return 0; }
    w->text = text;

    gDialect = detect_dialect(text);
    dlog_write_chk(debugOn, "adv_load_world dialect=%d %s", gDialect, MAC_ARCH_STR);

    /* --- pass 1: measure --- */
    for (line = text; line && *line; line = next) {
        int sec;
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        if (section_marker(line, &sec)) {
            section = (sec == -1) ? 0 : logical_section(sec);
            continue;
        }
        if (!section) continue;
        {
            char *t; char save[256]; int id;
            strncpy(save, line, sizeof(save) - 1); save[sizeof(save) - 1] = '\0';
            id = split_id(save, &t);
            if (id < 0) continue;
            if (section == 1 && id > maxRoom) maxRoom = id;
            if (section == 5 && id > maxObj && id < 1000) {
                /* Skip PROPERTY-STATE keys, which are zero-padded to a
                 * fixed width. Counting them as object numbers made a
                 * key like "800" set maxObj to 800 -- Woods 430 then
                 * reported 800 objects instead of about 69, and every
                 * loop over objects ran ten times too far. */
                int pw = (gDialect == DIALECT_SYMBOLIC) ? 4 : 3;
                int kw = 0;
                while (save[kw] >= '0' && save[kw] <= '9') kw++;
                if (kw != pw) maxObj = id;
            }
            if (section == 7 && id > maxObj) maxObj = id;
            if (section == 6 && id > maxMsg) maxMsg = id;
            if (section == LSEC_TRAVEL) w->travelCount++;
            if (section == LSEC_VOCAB)  w->vocabCount++;
            if (section == 10) w->classCount++;
            if (section == 11) w->hintCount++;
        }
    }
    if (maxRoom < 1 || maxRoom > ADV_ROOM_LIMIT) {
        gError = "campaign has an unsupported number of rooms";
        free_world(w); return 0;
    }

    /* Section 3 lists several motions per line; allow for that. */
    w->travelCount *= 8;

    w->roomCount    = maxRoom;
    w->objectCount  = maxObj;
    w->messageCount = maxMsg + 1;
    w->rooms    = (AdvRoom *)   calloc((size_t)maxRoom + 1, sizeof(AdvRoom));
    w->travel   = (AdvTravel *) calloc((size_t)w->travelCount + 1, sizeof(AdvTravel));
    w->vocab    = (AdvVocab *)  calloc((size_t)w->vocabCount + 1, sizeof(AdvVocab));
    w->objects  = (AdvObject *) calloc((size_t)maxObj + 1, sizeof(AdvObject));
    w->messages = (const char **)calloc((size_t)w->messageCount + 1, sizeof(char *));
    w->classes  = (AdvClass *)  calloc((size_t)w->classCount + 1, sizeof(AdvClass));
    w->hints    = (AdvHint *)   calloc((size_t)w->hintCount + 1, sizeof(AdvHint));
    w->propPool = (const char **)calloc((size_t)(maxObj + 1) * 8, sizeof(char *));
    if (!w->rooms || !w->travel || !w->vocab || !w->objects ||
        !w->messages || !w->classes || !w->hints || !w->propPool) {
        gError = "out of memory building the campaign tables";
        free_world(w); return 0;
    }

    /* --- pass 2: fill. The text block is reused in place: each string
     * points into it, and the newlines that separated continuation
     * lines are rewritten as '\n' inside the stored text. --- */
    {
        int travelN = 0, vocabN = 0, classN = 0, hintN = 0;
        int curObj = 0, lastProp = -1, propN = 0;
        char *p = text;
        section = 0;
        /* the first pass replaced newlines with NULs; walk the same way */
        for (i = 0, line = text; i <= len; i++) {
            if (text[i] != '\0' && i != len) continue;
            next = text + i + 1;
            {
                int sec;
                if (section_marker(line, &sec)) {
                    section = (sec == -1) ? 0 : logical_section(sec);
                    line = next; continue;
                }
            }
            if (!section || !*line) { line = next; continue; }
            {
                char *t; int id = split_id(line, &t);
                if (id < 0) { line = next; continue; }
                switch (section) {
                case 1:
                    if (id >= 1 && id <= maxRoom)
                        append_continuation(&w->rooms[id].longDesc, t);
                    break;
                case 2:
                    if (id >= 1 && id <= maxRoom && !w->rooms[id].shortDesc)
                        w->rooms[id].shortDesc = t;
                    break;
                case LSEC_TRAVEL: {
                    char *q = t; int dest = atoi(q);
                    while (*q && *q != ' ' && *q != '\t') q++;
                    while (*q) {
                        int m;
                        while (*q == ' ' || *q == '\t') q++;
                        if (!*q) break;
                        if (gDialect == DIALECT_SYMBOLIC) {
                            /* the motion is a WORD; resolve it against the
                             * vocabulary, which section 3 already supplied */
                            m = resolve_word(w->vocab, vocabN, q);
                        } else {
                            m = atoi(q);
                        }
                        while (*q && *q != ' ' && *q != '\t') q++;
                        if (m >= 0 && travelN < w->travelCount) {
                            w->travel[travelN].from   = (short)id;
                            w->travel[travelN].motion = (short)m;
                            w->travel[travelN].dest   = (short)(dest % 1000);
                            w->travel[travelN].cond   = (short)(dest / 1000);
                            travelN++;
                        }
                    }
                    break;
                }
                case LSEC_VOCAB:
                    if (vocabN < w->vocabCount) {
                        char *q = t;
                        int wlen = 0;
                        while (*q && *q != ' ' && *q != '\t' && *q != '\r') q++;
                        *q = '\0';
                        for (q = t; *q; q++)
                            if (*q >= 'A' && *q <= 'Z') *q = (char)(*q - 'A' + 'a');
                        /* Keep the word in FULL.
                         *
                         * Classic files store vocabulary already cut to
                         * five characters; the symbolic dialect stores
                         * whole words ("BILLBOARD", "NORTHEAST"). The
                         * lookup handles both by trying an exact match
                         * first and a 5-character match second, so
                         * nothing is lost either way -- and keeping the
                         * full word lets NORTHEAST and NORTHWEST stay
                         * distinct from NORTH, which truncating merged
                         * into a single ambiguous entry. */
                        (void)wlen;
                        w->vocab[vocabN].word = t;
                        w->vocab[vocabN].id = (short)id;
                        vocabN++;
                    }
                    break;
                case 5:
                    /* a 3-digit zero-padded id is a property state of the
                     * object most recently named */
                    {
                    /* Distinguishing a PROPERTY-STATE line from an
                     * OBJECT-NAME line, which is trickier than it looks.
                     *
                     * Property keys are zero-padded to a fixed width --
                     * 3 in the classic dialect (000/100/200), 4 in the
                     * symbolic one (0000/1000/2000). Object numbers are
                     * plain integers. An earlier heuristic here said
                     * "3+ leading digits AND starts with 0" and got
                     * BOTH cases wrong:
                     *   - object 116 in Long 751 has three digits, so
                     *     it was mistaken for a property key and every
                     *     object numbered 100+ silently lost its name
                     *     (READ BILLBOARD then failed, since the
                     *     billboard is object 116);
                     *   - property states 1000 and 2000 do not start
                     *     with '0', so in the symbolic dialect only
                     *     state 0 was ever parsed.
                     *
                     * The width is known from the dialect, so use it:
                     * a key is a property state exactly when its digit
                     * count matches. */
                    int propWidth = (gDialect == DIALECT_SYMBOLIC) ? 4 : 3;
                    int keyw = 0;
                    while (line[keyw] >= '0' && line[keyw] <= '9') keyw++;
                    if (keyw == propWidth && (line[keyw] == '\0' ||
                                              line[keyw] == ' ' ||
                                              line[keyw] == '\t')) {
                        int div = 1, kk;
                        int idx;
                        for (kk = 1; kk < propWidth; kk++) div *= 10;
                        idx = id / div;
                        if (curObj >= 1 && curObj <= maxObj) {
                            const char **slot = w->propPool + curObj * 8;
                            if (idx >= 0 && idx < 8) {
                                if (idx == lastProp && slot[idx]) {
                                    append_continuation(&slot[idx], t);
                                } else {
                                    slot[idx] = t;
                                    if (idx + 1 > w->objects[curObj].propCount)
                                        w->objects[curObj].propCount = (short)(idx + 1);
                                }
                                lastProp = idx;
                            }
                        }
                    } else if (id >= 1 && id <= maxObj) {
                        curObj = id; lastProp = -1;
                        w->objects[id].immovable = (short)(t[0] == '*');
                        w->objects[id].name = (t[0] == '*') ? t + 1 : t;
                        w->objects[id].props = w->propPool + id * 8;
                        w->objects[id].initLoc = -1;
                        w->objects[id].initLoc2 = -1;
                    }
                    }
                    break;
                case 6:
                    if (id >= 0 && id <= maxMsg)
                        append_continuation(&w->messages[id], t);
                    break;
                case 7:
                    if (id >= 1 && id <= maxObj) {
                        char *q = t;
                        int loc = atoi(q);
                        /* A NEGATIVE starting location appears in Long 751
                         * (objects 16, 65 and 81) and its magnitude is
                         * always a valid room. The format's fixd
                         * convention is that a non-positive value marks an
                         * object fixed in place, so this is read as
                         * "present at room |loc|, immovable".
                         *
                         * INFERENCE, not verified: we have Long 751's data
                         * but not its source. If it is wrong the object is
                         * merely fixed instead of portable, which is a far
                         * smaller error than leaving it at a negative room
                         * where it could never be found at all. */
                        if (loc < 0) {
                            loc = -loc;
                            w->objects[id].immovable = 1;
                        }
                        w->objects[id].initLoc = (short)loc;
                        while (*q && *q != ' ' && *q != '\t') q++;
                        while (*q == ' ' || *q == '\t') q++;
                        w->objects[id].initLoc2 = (short)(*q ? atoi(q) : -1);
                        if (gDialect == DIALECT_SYMBOLIC) {
                            /* ... obj loc loc2 WEIGHT name ...
                             * weight 0 marks an object fixed in place */
                            while (*q && *q != ' ' && *q != '\t') q++;
                            while (*q == ' ' || *q == '\t') q++;
                            if (*q) w->objects[id].immovable = (short)(atoi(q) == 0);
                        }
                    }
                    break;
                case 9: {
                    char *q = t;
                    while (*q) {
                        int r;
                        while (*q == ' ' || *q == '\t') q++;
                        if (!*q) break;
                        r = atoi(q);
                        while (*q && *q != ' ' && *q != '\t') q++;
                        if (r >= 1 && r <= maxRoom) w->rooms[r].cond |= (unsigned short)(1 << id);
                    }
                    break;
                }
                case 10:
                    if (classN < w->classCount) {
                        w->classes[classN].threshold = id;
                        w->classes[classN].text = t;
                        classN++;
                    }
                    break;
                case 11:
                    if (hintN < w->hintCount) {
                        char *q = t; int f[4], k;
                        for (k = 0; k < 4; k++) {
                            while (*q == ' ' || *q == '\t') q++;
                            f[k] = atoi(q);
                            while (*q && *q != ' ' && *q != '\t') q++;
                        }
                        w->hints[hintN].number   = (short)id;
                        w->hints[hintN].turns    = (short)f[0];
                        w->hints[hintN].cost     = (short)f[1];
                        w->hints[hintN].question = (short)f[2];
                        w->hints[hintN].answer   = (short)f[3];
                        hintN++;
                    }
                    break;
                default: break;
                }
            }
            line = next;
        }
        w->travelCount = travelN;
        w->vocabCount  = vocabN;
        w->classCount  = classN;
        w->hintCount   = hintN;
        (void)p; (void)propN;
    }

    if (w->travelCount == 0 || w->vocabCount == 0) {
        gError = "campaign file has no travel table or vocabulary";
        free_world(w); return 0;
    }

    /* --- swap it in --- */
    if (gLoaded) free_world(gLoaded);
    gLoaded = w;
    advent_rooms         = w->rooms;
    advent_room_count    = w->roomCount;
    advent_travel        = w->travel;
    advent_travel_count  = w->travelCount;
    advent_vocab         = w->vocab;
    advent_vocab_count   = w->vocabCount;
    advent_objects       = w->objects;
    advent_object_count  = w->objectCount;
    advent_messages      = w->messages;
    advent_message_count = w->messageCount;
    advent_classes       = w->classes;
    advent_class_count   = w->classCount;
    advent_hints         = w->hints;
    advent_hint_count    = w->hintCount;
    return 1;
}
