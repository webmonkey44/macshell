/*
 * bindings.c -- see bindings.h.
 *
 * ONE TABLE DRIVES ALL THREE SURFACES. A command appears in the menu
 * bar, answers a Command chord, and is advertised along the bottom of
 * nano's own screen. Maintained separately those three drift, and
 * drifting is precisely the bug this replaced: the menus once said
 * Cmd-X was Cut while nano's own bar said ^X was Exit. So each row
 * below carries the menu position, both key letters, both displayed
 * names, and both key-bar strings, and every surface is generated from
 * it.
 */

#include <MacTypes.h>
#include <Menus.h>

#include <stddef.h>
#include <string.h>

/* nano's own header, for the real keystruct and sclist. Verified to
 * coexist with the Toolbox headers above rather than assumed to --
 * declaring a private copy of another project's struct is how a port
 * acquires a silent breakage at the next release. */
#include "prototypes.h"

#include "bindings.h"

/* libcommon's config API, DECLARED rather than included.
 *
 * Its header is called config.h and so is nano's, and nano's is on
 * this target's include path ahead of everything. Two headers of one
 * name on one include path is a trap this port has already paid for
 * more than once, so the three functions are named here instead. */
int   config_select(const char *path);
int   config_set(const char *key, const char *value);
char *config_get(const char *key, char *buf, size_t bufsize);

#define CONFIG_FILE "nano.ini"
#define CONFIG_KEY  "bindings"
#define CONFIG_EOL  "maceol"
/* Must match HANDOFF_KEY in shared/libmacshell/shlaunch_mac.c -- the
 * shell writes this key and this reads it. */
#define CONFIG_HANDOFF   "openfile"
#define SH_HANDOFF_MAX   256

/* The compat layer's line-ending switch. Declared rather than reached
 * through a header for the same reason as the config functions above:
 * this file cannot safely add another include directory. */
void posix_set_mac_eol(int on);
int  posix_get_mac_eol(void);

/* The Command glyph in Mac Roman: Monaco and Chicago draw it as the
 * cloverleaf, so nano's key bar reads the way a Mac user expects.
 *
 * ONE COSMETIC DISCREPANCY, checked rather than assumed. 0x11 is below
 * 0x20, and nano's advance_over() charges any such byte TWO columns on
 * the assumption it will be displayed as "^Q". The screen layer draws
 * it as a single glyph, so nano believes each of these strings is one
 * column wider than it is.
 *
 * It is harmless, and the reason is worth recording so nobody has to
 * work it out twice: bottombars() positions every item absolutely,
 * with wmove(footwin, row, (index / 2) * itemwidth), so a miscount
 * inside one item cannot shift any other. The only effect is that the
 * description beside the key gets one column less room than it could
 * have had. Spelling it "Cmd-Q" instead would measure correctly and
 * cost three columns in a bar that is already tight. */
#define CMD "\021"

#define MENU_FILE   129
#define MENU_EDIT   130
#define MENU_SEARCH 131
#define MENU_KEYS   132

typedef struct {
    short       menu, item;
    char        nanoKey, macKey;    /* 0 = no Command equivalent */
    const char *nanoName, *macName;
    /* What nano's bottom bar advertises. A NULL macBar means this mode
     * does not change how the command is reached, so the bar keeps
     * nano's own string. Naming a Command key that does not exist
     * would be worse than saying nothing. */
    const char *nanoBar, *macBar;
} BindRow;

static const BindRow kRows[] = {
 /* menu        item nano mac  nano name       mac name          bar    mac bar  */
 { MENU_FILE,   1,   'R','O',  "Read File",    "Open\311",       "^R",  CMD "O" },
 { MENU_FILE,   2,   'O', 0,   "Write Out",    "Save As\311",    "^O",  NULL    },
 { MENU_FILE,   3,   'S','S',  "Save",         "Save",           "^S",  CMD "S" },
 { MENU_FILE,   5,   'X','Q',  "Exit",         "Quit",           "^X",  CMD "Q" },
 { MENU_EDIT,   1,   'K','X',  "Cut Text",     "Cut",            "^K",  CMD "X" },
 { MENU_EDIT,   2,   'U','V',  "Uncut Text",   "Paste",          "^U",  CMD "V" },
 { MENU_EDIT,   4,   'J','J',  "Justify",      "Justify",        "^J",  CMD "J" },
 { MENU_SEARCH, 1,   'W','F',  "Where Is",     "Find\311",       "^W",  CMD "F" },
 { MENU_SEARCH, 2,    0, 'G',  "Where Is Next","Find Again",     "M-W", CMD "G" },
 { MENU_SEARCH, 3,    0, 'R',  "Replace",      "Replace\311",    "^\\", CMD "R" },
 { MENU_SEARCH, 5,    0, 'L',  "Go To Line",   "Go To Line\311", "^_",  CMD "L" },
 { MENU_KEYS,   5,   'G','/',  "Get Help",     "Help",           "^G",  CMD "/" }
};

#define NROWS ((int)(sizeof(kRows) / sizeof(kRows[0])))

static int gMode = BIND_NANO;
static int gBarDirty = 1;

int bind_mode(void) { return gMode; }

/* ---- persistence -------------------------------------------------- */

void bind_load(void) {
    char buf[32];
    config_select(CONFIG_FILE);
    buf[0] = '\0';
    if (config_get(CONFIG_KEY, buf, sizeof(buf))) {
        gMode = (strcmp(buf, "mac") == 0) ? BIND_MAC : BIND_NANO;
    } else {
        /* No file, or no such key. Write the default out so nano.ini
         * exists and shows what the setting is called -- a config file
         * that only appears once you have changed something is a
         * config file nobody discovers. */
        gMode = BIND_NANO;
        config_set(CONFIG_KEY, "nano");
    }

    buf[0] = '\0';
    if (config_get(CONFIG_EOL, buf, sizeof(buf)))
        posix_set_mac_eol(strcmp(buf, "yes") == 0);
    else {
        posix_set_mac_eol(0);
        config_set(CONFIG_EOL, "no");
    }

    gBarDirty = 1;
}

/* The file macshell asked us to open, if any.
 *
 * macshell launches this application rather than linking it -- nano is
 * GPL-3.0 and linking would oblige macshell to become GPL-3.0 too --
 * so the two communicate through this settings file rather than
 * through a function call. macshell writes the path just before
 * launching; see shlaunch_mac.c, which explains why this rather than
 * the Finder's 'odoc' Apple Event.
 *
 * The key is CLEARED as it is read. Otherwise the next launch from the
 * Finder, with no document at all, would silently reopen whatever the
 * shell asked for last time. */
int bind_take_handoff(char *buf, int cap) {
    char tmp[SH_HANDOFF_MAX];

    config_select(CONFIG_FILE);
    tmp[0] = '\0';
    if (!config_get(CONFIG_HANDOFF, tmp, sizeof(tmp)) || tmp[0] == '\0')
        return 0;

    config_set(CONFIG_HANDOFF, "");
    if ((int)strlen(tmp) >= cap) return 0;
    strcpy(buf, tmp);
    return 1;
}

int bind_mac_eol(void) { return posix_get_mac_eol(); }

void bind_set_mac_eol(int on) {
    posix_set_mac_eol(on);
    config_select(CONFIG_FILE);
    config_set(CONFIG_EOL, on ? "yes" : "no");
}

static void bind_save(void) {
    config_select(CONFIG_FILE);
    config_set(CONFIG_KEY, gMode == BIND_MAC ? "mac" : "nano");
}

/* ---- the menu bar -------------------------------------------------- */

static void ToPascal(const char *s, Str255 out) {
    int n = 0;
    while (s[n] && n < 254) { out[n + 1] = (unsigned char)s[n]; n++; }
    out[0] = (unsigned char)n;
}

void bind_apply_menus(void) {
    int i;
    for (i = 0; i < NROWS; i++) {
        const BindRow *r = &kRows[i];
        MenuHandle m = GetMenuHandle(r->menu);
        Str255 name;
        char key = (gMode == BIND_MAC) ? r->macKey : r->nanoKey;
        if (!m) continue;
        ToPascal((gMode == BIND_MAC) ? r->macName : r->nanoName, name);
        SetMenuItemText(m, r->item, name);
        /* A command character of 0 is the Menu Manager's "no
         * equivalent", which is right for an item that has no letter
         * in this mode. */
        SetItemCmd(m, r->item, (short)(key ? key : 0));
    }
}

/* ---- nano's own key bar -------------------------------------------- */

/* nano draws its bottom two lines straight from sclist: bottombars()
 * calls post_one_key(s->keystr, ...). keystr is a `const char *` that
 * nano only ever reads, so pointing it at one of our strings relabels
 * the bar with no patch to nano and nothing to reapply at its next
 * release.
 *
 * Matching is by CURRENT string, so this converts in both directions
 * without needing to remember what was there before. Several entries
 * legitimately share a spelling (^K is bound in more than one menu);
 * rewriting all of them is correct. */
void bind_apply_keybar(void) {
    keystruct *s;
    int i;

    if (!gBarDirty) return;
    gBarDirty = 0;

    for (s = sclist; s != NULL; s = s->next) {
        if (s->keystr == NULL) continue;
        for (i = 0; i < NROWS; i++) {
            const BindRow *r = &kRows[i];
            if (r->macBar == NULL) continue;      /* unchanged in Mac mode */
            if (gMode == BIND_MAC) {
                if (strcmp(s->keystr, r->nanoBar) == 0) {
                    s->keystr = r->macBar;
                    break;
                }
            } else {
                if (strcmp(s->keystr, r->macBar) == 0) {
                    s->keystr = r->nanoBar;
                    break;
                }
            }
        }
    }
}

void bind_set_mode(int mode) {
    if (mode == gMode) return;
    gMode = mode;
    gBarDirty = 1;
    bind_apply_menus();
    bind_apply_keybar();

    /* Repaint the bar now rather than whenever nano next happens to.
     *
     * Calling bottombars() directly, rather than injecting a refresh
     * chord: ^L is only `full_refresh` outside the main edit menu. In
     * MMAIN it is `do_center`, which scrolls the view -- a visible
     * side effect nobody asked for by picking a menu item. (^L differs
     * between the two builds because NANO_TINY is not defined here:
     * our config.h sets ENABLE_TINY, but nano's tiny checks test
     * NANO_TINY, which only autoconf ever defines. This build is
     * therefore the FULL nano, not the tiny one.) */
    bottombars(currmenu);

    bind_save();
}
