/*
 * textgame.h -- a common face for the three text games, so each
 * platform needs ONE frontend rather than three.
 *
 * Adventure, Wump and SpiRHunt already have the same shape: a core
 * library with no I/O of its own, a reset entry point, and a
 * "feed one line" entry point. They differ only in the names of
 * those functions and of their output callbacks (adv_puts / wu_puts /
 * sh_puts). This header hides that difference behind one descriptor,
 * so the console, X11 and Win32 frontends are each written once and
 * compiled once per game.
 *
 * Build one binary per game by defining exactly one of:
 *     TG_GAME_ADVENTURE, TG_GAME_WUMP, TG_GAME_SPIRHUNT
 *
 * Tetris is deliberately NOT covered here: it is a real-time grid
 * game, not a line-driven one, so it gets its own per-platform
 * frontend.
 */
#pragma once

/* ---- what a platform frontend must provide ---- */

/* Called by the game to emit a line (a newline is implied). */
void tg_out_puts(const char *s);

/* Called by the game to emit formatted text (no implied newline). */
void tg_out_printf(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* ---- what the adapter provides to the frontend ---- */

typedef struct {
    const char *name;        /* window title / banner */
    const char *saveFile;    /* default save file name, or NULL */
    void (*reset)(void);     /* start a fresh game (prints its own intro) */
    int  (*feed)(const char *line);  /* 1 = keep playing, 0 = game over */
    int  (*isOver)(void);    /* non-zero once the game has ended */
    /* Adventure asks "would you like instructions?" before play; the
     * other two start immediately. The frontends use this to decide
     * whether the first line typed is an answer or a command. */
    int  wantsIntroPrompt;

    /* Optional. NULL for the games; the shell supplies them.
     *   prompt()  the string to draw before the input caret
     *   history() walks previous input backwards -- offset 1 is the
     *             most recent -- for up-arrow recall */
    const char *(*prompt)(void);
    const char *(*history)(int offset);
} TextGame;

extern const TextGame tg_game;

/* Save/restore, where the game supports it (Adventure does; the other
 * two do not, and these return 0). */
int tg_save(const char *path);
int tg_restore(const char *path);
int tg_supports_save(void);

/* ---- campaigns ----
 * Adventure can switch between several worlds; the other two games
 * have exactly one. Frontends use tg_campaign_count() to decide
 * whether to build a Campaign menu at all, so nothing game-specific
 * leaks into them. */
int         tg_campaign_count(void);       /* 0 or 1 = no menu needed */
const char *tg_campaign_name(int index);
int         tg_campaign_available(int index);  /* data file present? */
int         tg_campaign_current(void);
int         tg_campaign_select(int index);     /* 1 on success */
const char *tg_campaign_error(void);           /* why a select failed */

/* ---- the hidden test suite ----
 * Mirrors the Mac build: the menu only appears when a file named
 * "testing" sits beside the executable. */
int tg_testing_enabled(void);
int tg_run_all_tests(void);
int tg_validate_all_campaigns(void);
int tg_validate_current_campaign(void);

/* Prints a short orientation block: the frontend keys/menus available,
 * and (when the game has more than one) the campaigns on offer with
 * the current one marked. Called once at startup by the GUI frontends,
 * where there is no command line to have read a README from.
 *
 * `keys` is the frontend's own key/menu summary, or NULL. */
void tg_print_intro(const char *keys);
