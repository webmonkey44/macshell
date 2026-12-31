/*
 * curses.h -- a curses subset for Classic Mac OS, over libmacscreen.
 *
 * Original to this project; permissive licence, so GPL programs may
 * link it. It implements the API, not anyone's implementation.
 *
 * SCOPE, chosen from measurement rather than guesswork: nano calls 30
 * distinct curses functions. Those 30 are here. ncurses is roughly
 * 100,000 lines and wants a terminfo database; none of that is needed
 * to put characters on a Macintosh screen.
 *
 * WHAT IS DELIBERATELY ABSENT
 *   colour     has_colors() returns FALSE and the colour calls are
 *              accepted and ignored. A Macintosh Plus has no Color
 *              QuickDraw, and a curses program is required to cope
 *              with a monochrome terminal, so this is a supported
 *              configuration rather than a gap.
 *   terminfo   there is one terminal and it is the window.
 *   pads, menus, forms, mouse, wide characters -- unused by nano.
 *
 * A window is an origin and a size over the single shared screen.
 * There is no separate backing store per window: wnoutrefresh() marks
 * the rows it covers and doupdate() draws them once, which is what
 * makes the double-buffered idiom nano uses behave correctly.
 */
#pragma once

/* A real curses.h drags in these, and programs rely on it -- 1,221
 * uses of `bool` and 121 of `FILE` failed in the first compile sweep
 * purely because this header was tidier than the one it replaces. */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdbool.h>

#include "macscreen.h"

typedef struct {
    int begy, begx;      /* origin on the screen */
    int rows, cols;
    int cury, curx;      /* cursor, relative to the origin */
    int attr;
    int scroll_ok;
} WINDOW;

extern WINDOW *stdscr;

/* curses publishes the screen size as globals; programs read them
 * directly rather than calling for them. */
extern int COLS;
extern int LINES;

/* curscr is curses' notion of what is physically on the screen, as
 * opposed to what has been written. There is one grid here and
 * libmacscreen already tracks which rows are dirty, so curscr is that
 * same grid -- a program touching it to force a repaint gets exactly
 * that, via touchwin/wredrawln. */
extern WINDOW *curscr;

#define OK   0
#define ERR (-1)
#define TRUE  1
#define FALSE 0

/* Attributes, mapped to the screen layer's. */
#define A_NORMAL     SCR_NORMAL
#define A_BOLD       SCR_BOLD
#define A_UNDERLINE  SCR_UNDERLINE
#define A_REVERSE    SCR_INVERSE
#define A_STANDOUT   SCR_INVERSE
#define A_DIM        SCR_NORMAL
#define A_BLINK      SCR_NORMAL      /* nothing blinks here */
#define COLOR_PAIR(n) ((void)(n), A_NORMAL)

/* Keys, forwarded from the screen layer. */
#define KEY_UP     SCR_KEY_UP
#define KEY_DOWN   SCR_KEY_DOWN
#define KEY_LEFT   SCR_KEY_LEFT
#define KEY_RIGHT  SCR_KEY_RIGHT
#define KEY_HOME   SCR_KEY_HOME
#define KEY_END    SCR_KEY_END
#define KEY_PPAGE  SCR_KEY_PGUP
#define KEY_NPAGE  SCR_KEY_PGDN
#define KEY_DC     SCR_KEY_DELETE
#define KEY_BACKSPACE 8
#define KEY_ENTER  13
#define KEY_RESIZE 0x200
#define KEY_IC     0x201      /* insert */
#define KEY_SIC    0x202      /* shift-insert */
#define KEY_CANCEL 0x203
#define KEY_F0     0x210
#define KEY_F(n)   (KEY_F0 + (n))

/* Shifted arrows and the shifted editing keys. A Macintosh keyboard
 * reports the modifier separately rather than as distinct key codes,
 * so nothing generates these -- but curses defines them and a program
 * switches on them, so they must exist and must not collide with a
 * code that IS generated. */
#define KEY_SLEFT  0x220
#define KEY_SRIGHT 0x221
#define KEY_SHOME  0x222
#define KEY_SEND   0x223
#define KEY_SDC    0x224
#define KEY_SPREVIOUS 0x225
#define KEY_SNEXT     0x226
#define KEY_BEG    0x227
#define KEY_SBEG   0x228

/* The numeric keypad corner keys. Same reasoning as the shifted keys:
 * a Macintosh keypad does not report them, but curses defines them and
 * a program switches on them, so they need distinct values. */
#define KEY_A1     0x230
#define KEY_A3     0x231
#define KEY_B2     0x232
#define KEY_C1     0x233
#define KEY_C3     0x234

/* The remaining shifted function keys a terminal might send. Nothing
 * here generates them; they exist so a switch over key codes compiles
 * and so no value collides with one that IS generated. */
#define KEY_SCANCEL   0x240
#define KEY_SSUSPEND  0x241
#define KEY_SEXIT     0x242
#define KEY_SFIND     0x243
#define KEY_SHELP     0x244
#define KEY_SPRINT    0x245
#define KEY_SSAVE     0x246
#define KEY_SUNDO     0x247
#define KEY_SREDO     0x248
#define KEY_SREPLACE  0x249
#define KEY_SUSPEND   0x24A
#define KEY_BTAB      0x24B      /* back-tab (shift-tab) */
#define KEY_EXIT      0x24C
#define KEY_FIND      0x24D
#define KEY_HELP      0x24E
#define KEY_PRINT     0x24F
#define KEY_UNDO      0x250
#define KEY_REDO      0x251
#define KEY_REPLACE   0x252
#define KEY_SAVE      0x253
#define KEY_REFRESH   0x254
#define KEY_MOUSE     0x255

WINDOW *initscr(void);
int  endwin(void);
WINDOW *newwin(int rows, int cols, int begy, int begx);
int  delwin(WINDOW *w);

int  wmove(WINDOW *w, int y, int x);
int  waddch(WINDOW *w, int ch);
int  waddstr(WINDOW *w, const char *s);
int  mvwaddstr(WINDOW *w, int y, int x, const char *s);
int  wprintw(WINDOW *w, const char *fmt, ...);
int  mvwprintw(WINDOW *w, int y, int x, const char *fmt, ...);
int  mvwaddch(WINDOW *w, int y, int x, int ch);
int  waddnstr(WINDOW *w, const char *s, int n);
int  mvwaddnstr(WINDOW *w, int y, int x, const char *s, int n);
int  wscrl(WINDOW *w, int n);
int  isendwin(void);
int  halfdelay(int tenths);
int  wclrtoeol(WINDOW *w);
int  wclrtobot(WINDOW *w);
int  werase(WINDOW *w);

int  wattron(WINDOW *w, int a);
int  wattroff(WINDOW *w, int a);
int  wattrset(WINDOW *w, int a);

int  wrefresh(WINDOW *w);
int  wnoutrefresh(WINDOW *w);
int  doupdate(void);
int  refresh(void);
int  wredrawln(WINDOW *w, int beg, int num);
int  touchwin(WINDOW *w);

int  wgetch(WINDOW *w);
int  getch(void);
int  ungetch(int ch);
int  keypad(WINDOW *w, int on);
int  nodelay(WINDOW *w, int on);
int  wtimeout(WINDOW *w, int delay);
int  raw(void);
int  cbreak(void);
int  noecho(void);
int  nonl(void);
int  typeahead(int fd);
int  scrollok(WINDOW *w, int on);
int  curs_set(int visibility);
int  beep(void);
int  flushinp(void);
void napms(int ms);

int  has_colors(void);
int  start_color(void);
int  init_pair(short pair, short f, short b);
int  use_default_colors(void);

#define getmaxyx(w, y, x) ((y) = (w)->rows, (x) = (w)->cols)
#define getyx(w, y, x)    ((y) = (w)->cury, (x) = (w)->curx)
#define wgetstr(w, s)     ERR
