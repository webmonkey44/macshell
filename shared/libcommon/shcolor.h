/*
 * shcolor.h -- ANSI colour, emitted by the shell and rendered (or
 * quietly dropped) by each frontend.
 *
 * ANSI escapes rather than a side-channel API, because that is what
 * `ls --color` and `grep --color` actually emit on Linux. It means the
 * console builds can hand the bytes straight to a real terminal and
 * get the right result for free, and it means colour is just another
 * property of the text rather than a parallel data path through every
 * widget.
 *
 * WHAT EACH FRONTEND DOES
 *   Unix/Windows console  passes the escapes through to the terminal
 *   X11                   parses them and sets the X foreground
 *   Win32 GUI             parses them and calls SetTextColor
 *   Mac native            parses them; uses Color QuickDraw where the
 *                         machine has it, ignores them where it does not
 *   Mac console           strips them -- RetroConsole cannot render them
 *
 * THE MAC CONSTRAINT, which shapes the whole design: this project
 * targets System 6 on a 68000, and those machines have NO Color
 * QuickDraw. A Mac Plus draws in black and white, full stop. So colour
 * can never be load-bearing: it may only reinforce something the text
 * already says. Nothing in the shell uses colour as the sole carrier
 * of meaning, and every renderer is free to drop it entirely.
 */
#pragma once

/* SGR codes, the subset worth having. */
#define SHC_RESET    0
#define SHC_BOLD     1
#define SHC_RED      31
#define SHC_GREEN    32
#define SHC_YELLOW   33
#define SHC_BLUE     34
#define SHC_MAGENTA  35
#define SHC_CYAN     36
#define SHC_WHITE    37

/* Backgrounds. shc_seq() formats whatever number it is given, so these
 * needed no new machinery -- but a run can now carry a foreground AND a
 * background at once, which the single-code shc_next_run() cannot
 * express. See shc_next_run2(). */
#define SHC_BG_BLACK   40
#define SHC_BG_RED     41
#define SHC_BG_GREEN   42
#define SHC_BG_YELLOW  43
#define SHC_BG_BLUE    44
#define SHC_BG_MAGENTA 45
#define SHC_BG_CYAN    46
#define SHC_BG_WHITE   47

/* Colour is on by default and can be turned off, matching
 * --color=never. A frontend that cannot render it should still leave
 * this alone and simply strip; the setting is the USER's preference,
 * not the renderer's capability. */
void shc_set_enabled(int on);
int  shc_enabled(void);

/* Returns the escape sequence for a code, or "" when colour is off,
 * so call sites can interpolate it unconditionally. */
const char *shc_seq(int sgr);

/* Removes every escape sequence from `s` in place, for renderers that
 * cannot show colour. Returns the new length. */
int shc_strip(char *s);

/* Walks a string as a sequence of coloured runs.
 *
 *   const char *p = line; int sgr = SHC_RESET;
 *   while ((run = shc_next_run(&p, &sgr, &len)) != NULL) { draw run }
 *
 * `*sgr` carries the active colour across calls, so a sequence that
 * spans the end of one run applies to the next. Returns NULL at the
 * end of the string. `len` is the run's length in bytes. */
const char *shc_next_run(const char **p, int *sgr, int *len);

/* The same walk, tracking foreground and background separately.
 *
 * shc_next_run() keeps ONE code, so "\033[37m\033[40m" leaves only the
 * background and the foreground is lost -- which is exactly what a
 * white-on-black prompt asks for. This carries both. `*fg` and `*bg`
 * are SGR codes, or SHC_RESET for "the renderer's default"; a reset
 * clears both.
 *
 * shc_next_run() is kept as it was, so the frontends that only ever
 * showed foregrounds need no change. */
const char *shc_next_run2(const char **p, int *fg, int *bg, int *len);
