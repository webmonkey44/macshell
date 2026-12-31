/*
 * macscreen.h -- a cursor-addressable character screen.
 *
 * Written for this project; permissive licence, deliberately
 * GPL-compatible so a GPL program (nano) may link it. See
 * tools/reference/editors/LICENCE-COMPATIBILITY.md.
 *
 * WHY THIS EXISTS
 * The transcript widget appends lines and cannot move backwards, so it
 * cannot host a full-screen program. RetroConsole can, but bombs on
 * 68k under Mini vMac. This is the third option: a character grid over
 * plain QuickDraw, using the same primitives the native frontends
 * already use, so it works on a 68000 with no Color QuickDraw.
 *
 * MODEL
 * A grid of cells, each a character plus an attribute. Writing touches
 * the grid and marks the row dirty; scr_refresh() draws only the dirty
 * rows. That is what keeps it usable on a slow machine: a full-screen
 * editor redraws constantly, and repainting everything would crawl.
 *
 * MEMORY: one static grid, no allocation. 80 x 200 cells at two bytes
 * is 32 KB, plus a dirty flag per row: enough for a full 1024 x 768
 * screen in Monaco 9. On a bigger screen the window is cut to the grid.
 */
#pragma once

#define SCR_MAX_ROWS 80
#define SCR_MAX_COLS 200

/* Attributes. Bold and underline go to TextFace, inverse swaps the
 * ink -- all of which work on a black-and-white screen. */
#define SCR_NORMAL     0
#define SCR_BOLD       1
#define SCR_UNDERLINE  2
#define SCR_INVERSE    4

/* Keys that are not characters. Returned by scr_getkey() above the
 * ASCII range so a caller can switch on them directly. */
#define SCR_KEY_UP     0x100
#define SCR_KEY_DOWN   0x101
#define SCR_KEY_LEFT   0x102
#define SCR_KEY_RIGHT  0x103
#define SCR_KEY_HOME   0x104
#define SCR_KEY_END    0x105
#define SCR_KEY_PGUP   0x106
#define SCR_KEY_PGDN   0x107
#define SCR_KEY_DELETE 0x108
#define SCR_KEY_QUIT   0x1FF   /* the window was closed */

/* No key arrived before the deadline. Negative so it cannot collide
 * with any character or SCR_KEY_* value, and so it maps straight onto
 * curses' ERR. */
#define SCR_KEY_NONE   (-1)

/* Takes over `window` as a character grid. The window keeps its own
 * font; the grid is sized from the font's metrics, which is why the
 * caller sets the font first and this reports the result. */
int  scr_open(void *window);
void scr_close(void);
int  scr_is_open(void);

void scr_size(int *rows, int *cols);

void scr_move(int row, int col);
void scr_get_cursor(int *row, int *col);

void scr_attr(int attr);
void scr_putc(char c);
void scr_puts(const char *s);
void scr_printf(const char *fmt, ...);

void scr_clear(void);          /* whole screen, cursor home */
void scr_clear_eol(void);      /* cursor to end of line */
void scr_clear_eos(void);      /* cursor to end of screen */

/* Draws the rows that changed. Nothing appears until this is called,
 * which lets a caller build a frame and show it in one go. */
void scr_refresh(void);

/* Blocks for a key, pumping events so the window stays alive. Returns
 * a character, or one of the SCR_KEY_* values. */
int  scr_getkey(void);

/* The same, with a deadline in ticks (60ths of a second):
 *   < 0   block, exactly as scr_getkey
 *     0   poll -- take a key if one is waiting, otherwise give up
 *   > 0   wait up to that long
 * Returns SCR_KEY_NONE if the wait expired with no key.
 *
 * This is what a curses `nodelay` or `halfdelay` needs underneath it.
 * A program that drains the keyboard by reading until the read fails
 * cannot be served by a blocking read alone -- it simply waits forever
 * on the key that was never coming. */
int  scr_getkey_timeout(long maxTicks);

/* Pause, keeping the window painted, WITHOUT eating keystrokes -- a
 * key pressed during the pause is still queued afterwards. Callers use
 * this to hold a message on screen long enough to be read. */
void scr_napms(int ms);

/* Show or hide the cursor. Hiding it matters while a caller repaints:
 * the cursor is an inverted cell, so one left behind is a black block
 * in the middle of the text. */
void scr_show_cursor(int on);

/* Repaint everything on the next refresh -- for an update event. */
void scr_invalidate(void);

/* Scrolls rows [top, bottom] by `lines`: positive moves text UP,
 * negative moves it down; uncovered rows are blanked.
 *
 * A REGION rather than the whole screen, because a full-screen program
 * scrolls only its text area and leaves its title and status lines
 * alone. Without this a curses `wscrl` has nothing to call and can
 * only ask for a repaint -- which redraws the grid UNCHANGED, so the
 * caller's assumption that the text moved is quietly wrong and the
 * display fills with rows in the wrong places. */
void scr_scroll(int top, int bottom, int lines);

/* ---- the Control key problem --------------------------------------
 *
 * A curses program is driven by Control chords, and a great many Macs
 * cannot send one. The Macintosh Plus keyboard (M0110A) has no Control
 * key AT ALL -- Shift, Option, Command and Caps Lock is the whole set
 * -- and the Plus is squarely inside this project's stated System 6+
 * target. Mini vMac emulates a Plus by default and takes the host
 * Control key for its own commands precisely BECAUSE the guest has no
 * use for it. So this is not an emulator quirk to work around; it is
 * real hardware that this layer has to answer for.
 *
 * The answer is to let more than one modifier stand in for Control,
 * and to let the application offer the choice. These are a bit mask.
 *
 * OPTION is the default stand-in rather than COMMAND. Option is not
 * spoken for anywhere in the Mac OS keyboard interface, while Command
 * carries every menu shortcut a Mac user already knows -- so Option
 * costs nothing and Command costs Quit, Save and Find. COMMAND is
 * offered anyway, because it is the more comfortable reach on some
 * keyboards; turning it on suppresses menu equivalents, and the menus
 * still work with the mouse.
 *
 * CONTROL stays on by default and costs nothing on machines without
 * the key. On an ADB keyboard it is simply the real thing. */
#define SCR_CTLMOD_CONTROL 0x01
#define SCR_CTLMOD_OPTION  0x02
#define SCR_CTLMOD_COMMAND 0x04

void scr_set_ctlmods(int mask);
int  scr_get_ctlmods(void);

/* Push a key into the stream, ahead of the keyboard. A menu item is
 * implemented by injecting the chord it stands for, which is why nano
 * needs no patch to gain menus: the editor cannot tell the difference.
 * Returns 0 if the small queue is full. */
int  scr_inject_key(int key);

/* The same for a whole string, so a caller can answer a hosted
 * program's text prompt -- a file dialog "types" the pathname it was
 * given. All or nothing: returns 0 without queueing anything if the
 * string does not fit, since half a pathname is worse than none. */
int  scr_inject_string(const char *s);

/* Called with the MenuSelect/MenuKey result when the user picks from
 * the menu bar. NULL (the default) means this layer does not touch the
 * menu bar at all, which is what a caller with no menus wants.
 *
 * The hook exists so that this layer stays free of any particular
 * application's menus -- it must remain linkable by GPL code without
 * dragging the rest of the project in. */
void scr_set_menu_hook(void (*hook)(long menuResult));

/* What the close box should deliver.
 *
 * By default scr_getkey returns SCR_KEY_QUIT, which suits a caller
 * written against this layer. It does NOT suit a program that was
 * written for a terminal and has never heard of SCR_KEY_QUIT: nano
 * reads 0x1FF, finds no binding for it, and discards it -- so the
 * close box silently did nothing at all.
 *
 * Setting a key here makes the close box inject that key instead, so
 * a caller can route the box to whatever chord means "quit" in the
 * program it is hosting. Zero restores the default. */
void scr_set_close_key(int key);

/* Called each time the layer is about to wait for a key.
 *
 * It exists because a hosted program finishes its own initialisation
 * long after the screen is opened, and a caller may need to reach into
 * that finished state -- nano builds its shortcut table well after
 * initscr(), and the frontend rewrites it to relabel the on-screen key
 * bar. The first key read is the earliest moment that table is
 * certain to exist. Keeping it a bare void(*)(void) is what stops this
 * layer needing to know any of that. */
void scr_set_idle_hook(void (*hook)(void));
