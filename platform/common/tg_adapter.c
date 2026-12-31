/*
 * tg_adapter.c -- maps one game's core onto the common TextGame
 * descriptor. Compiled once per game, selected by a -D flag.
 *
 * This is also where each game's output callbacks are defined: the
 * cores call adv_puts()/wu_puts()/sh_puts(), and those all forward to
 * the platform's single tg_out_puts(). That indirection is what lets
 * the console, X11 and Win32 frontends be game-agnostic.
 */

#include "textgame.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

/* ------------------------------------------------------------------ */
#if defined(TG_GAME_ADVENTURE)

#include "adventure_core.h"
#include "advent_campaign.h"
#include "advent_loader.h"
#include "adventure_test.h"

void adv_puts(const char *s) { tg_out_puts(s); }
void adv_printf(const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    tg_out_printf("%s", buf);
}

/* Adventure's first line is the yes/no answer to the instructions
 * question; after that every line is a command. The turn bookkeeping
 * (lamp, darkness) lives in adv_begin_turn(). */
static int a_introDone;

static void a_reset(void) {
    reset_world();
    /* The banner (message 65) already ends with "Would you like
     * instructions?", so adding our own prompt would ask twice. */
    adv_print_banner();
    a_introDone = 0;
}
static int a_feed(const char *line) {
    char buf[256];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    if (!a_introDone) {
        a_introDone = 1;
        if (buf[0] == 'y' || buf[0] == 'Y') adv_print_instructions();
        describe_room(1);
        adv_begin_turn();
        return 1;
    }
    if (!adv_process_line(buf)) {
        adv_print_game_over_summary();
        return 0;
    }
    adv_begin_turn();
    return 1;
}

static int a_over(void) { return game_over != 0; }

const TextGame tg_game = {
    "Adventure", "adventure.sav", a_reset, a_feed, a_over, 1, NULL, NULL
};
int tg_save(const char *p)    { return adv_save_game(p); }
int tg_restore(const char *p) { return adv_restore_game(p); }
int tg_supports_save(void)    { return 1; }

int         tg_campaign_count(void)          { return ADV_CAMPAIGN_COUNT; }
const char *tg_campaign_name(int i)          { return adv_campaign_name(i); }
int         tg_campaign_available(int i)     { return adv_campaign_available(i); }
int         tg_campaign_current(void)        { return adv_campaign; }
const char *tg_campaign_error(void)          { return adv_load_error(); }

int tg_campaign_select(int i) {
    if (!adv_set_campaign(i)) return 0;
    /* A campaign change replaces the world, so the game restarts in it
     * rather than leaving the player standing in a room that no longer
     * exists. */
    a_introDone = 1;
    describe_room(1);
    adv_begin_turn();
    return 1;
}

int tg_testing_enabled(void)            { return adv_testing_enabled(); }
int tg_run_all_tests(void)              { return adv_run_all_tests(); }
int tg_validate_all_campaigns(void)     { return adv_run_all_campaign_tests(); }
int tg_validate_current_campaign(void)  { return adv_validate_campaign(adv_campaign); }

/* ------------------------------------------------------------------ */
#elif defined(TG_GAME_WUMP)

#include "wump_core.h"

void wu_puts(const char *s) { tg_out_puts(s); }
void wu_printf(const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    tg_out_printf("%s", buf);
}

static void w_reset(void) { wu_reset_world(); }
static int  w_feed(const char *line) { return wu_feed_line(line); }
static int  w_over(void) { return game_over != 0; }

const TextGame tg_game = {
    "Hunt the Wumpus", NULL, w_reset, w_feed, w_over, 0, NULL, NULL
};
int tg_save(const char *p)    { (void)p; return 0; }
int tg_restore(const char *p) { (void)p; return 0; }
int tg_supports_save(void)    { return 0; }

/* Single-world games: no Campaign menu, no test suite. Frontends check
 * tg_campaign_count() and tg_testing_enabled() and simply omit those
 * menus. */
int         tg_campaign_count(void)      { return 1; }
const char *tg_campaign_name(int i)      { (void)i; return tg_game.name; }
int         tg_campaign_available(int i) { (void)i; return 1; }
int         tg_campaign_current(void)    { return 0; }
int         tg_campaign_select(int i)    { (void)i; return 0; }
const char *tg_campaign_error(void)      { return "this game has only one world"; }
int tg_testing_enabled(void)           { return 0; }
int tg_run_all_tests(void)             { return 0; }
int tg_validate_all_campaigns(void)    { return 0; }
int tg_validate_current_campaign(void) { return 0; }

/* ------------------------------------------------------------------ */
#elif defined(TG_GAME_SPIRHUNT)

#include "spirhunt_core.h"

void sh_puts(const char *s) { tg_out_puts(s); }
void sh_printf(const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    tg_out_printf("%s", buf);
}

static void s_reset(void) { sh_reset_world(); }
static int  s_feed(const char *line) { return sh_feed_line(line); }
static int  s_over(void) { return game_over != 0; }

const TextGame tg_game = {
    "SpiRHunt", NULL, s_reset, s_feed, s_over, 0, NULL, NULL
};
int tg_save(const char *p)    { (void)p; return 0; }
int tg_restore(const char *p) { (void)p; return 0; }
int tg_supports_save(void)    { return 0; }

/* Single-world games: no Campaign menu, no test suite. Frontends check
 * tg_campaign_count() and tg_testing_enabled() and simply omit those
 * menus. */
int         tg_campaign_count(void)      { return 1; }
const char *tg_campaign_name(int i)      { (void)i; return tg_game.name; }
int         tg_campaign_available(int i) { (void)i; return 1; }
int         tg_campaign_current(void)    { return 0; }
int         tg_campaign_select(int i)    { (void)i; return 0; }
const char *tg_campaign_error(void)      { return "this game has only one world"; }
int tg_testing_enabled(void)           { return 0; }
int tg_run_all_tests(void)             { return 0; }
int tg_validate_all_campaigns(void)    { return 0; }
int tg_validate_current_campaign(void) { return 0; }

/* ------------------------------------------------------------------ */
#elif defined(TG_GAME_SHELL)

/* macshell presents itself as a line app so it reuses the console, X11
 * and Win32 frontends unchanged rather than duplicating several hundred
 * lines of window code. The shell is line-driven exactly like the
 * games; it just happens to run commands instead of turns. */

#include "shell.h"

void sh_out(const char *s) { tg_out_puts(s); }
void sh_outf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    tg_out_printf("%s", buf);
}

static int sh_done;

static void sh_reset(void) { sh_done = 0; sh_init(); }

static int sh_feed(const char *line) {
    /* sh_run_line returns 1 to exit; the frontend contract is the
     * opposite -- 1 means keep going. */
    if (sh_run_line(line)) { sh_done = 1; return 0; }
    return 1;
}

static int sh_over(void) { return sh_done; }

const TextGame tg_game = {
    "macshell", NULL, sh_reset, sh_feed, sh_over, 0,
    sh_prompt, sh_history_recall
};

int tg_save(const char *p)    { (void)p; return 0; }
int tg_restore(const char *p) { (void)p; return 0; }
int tg_supports_save(void)    { return 0; }

int         tg_campaign_count(void)      { return 1; }
const char *tg_campaign_name(int i)      { (void)i; return tg_game.name; }
int         tg_campaign_available(int i) { (void)i; return 1; }
int         tg_campaign_current(void)    { return 0; }
int         tg_campaign_select(int i)    { (void)i; return 0; }
const char *tg_campaign_error(void)      { return "macshell has no campaigns"; }
int tg_testing_enabled(void)           { return 0; }
int tg_run_all_tests(void)             { return 0; }
int tg_validate_all_campaigns(void)    { return 0; }
int tg_validate_current_campaign(void) { return 0; }

/* ------------------------------------------------------------------ */
#else
#error "define exactly one of TG_GAME_ADVENTURE, TG_GAME_WUMP, TG_GAME_SPIRHUNT, TG_GAME_SHELL"
#endif

/* ------------------------------------------------------------------ */
/* Shared startup banner (see textgame.h).
 *
 * Lives here rather than in each frontend so the wording stays
 * consistent between the X11 and Windows builds, and so a game with
 * one world simply omits the campaign section. */
void tg_print_intro(const char *keys) {
    int n = tg_campaign_count();
    tg_out_puts("");
    if (n > 1) {
        int i;
        tg_out_printf("Campaigns available (%d):\n", n);
        for (i = 0; i < n; i++) {
            tg_out_printf("   %d. %s%s%s\n", i + 1, tg_campaign_name(i),
                          i == tg_campaign_current() ? "   <- current" : "",
                          tg_campaign_available(i) ? "" : "   (data file missing)");
        }
        tg_out_puts("");
    }
    if (keys && keys[0]) {
        tg_out_puts(keys);
        tg_out_puts("");
    }
    if (tg_campaign_count() > 1)
        tg_out_puts("Type \"?\" for every action word this campaign accepts.");
    tg_out_puts("");
    tg_out_puts("Commands: movement (N/S/E/W/UP/DOWN, or the full words),");
    tg_out_puts("  TAKE / GET / GRAB <thing>      DROP / PUT <thing>");
    tg_out_puts("  LOOK / SEE / L                 INVENTORY / I");
    tg_out_puts("  OPEN / UNLOCK <thing>          CLOSE / LOCK <thing>");
    tg_out_puts("  ATTACK / KILL <thing>          THROW / TOSS <thing>");
    if (tg_supports_save())
        tg_out_puts("  SAVE / RESTORE                 SCORE     QUIT");
    else
        tg_out_puts("  SCORE                          QUIT");
    tg_out_puts("");
}
