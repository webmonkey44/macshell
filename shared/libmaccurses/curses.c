/*
 * curses.c -- see curses.h. Original to this project.
 *
 * Everything is expressed in terms of libmacscreen: this file owns no
 * drawing code, only the window bookkeeping curses adds on top of a
 * character grid.
 */

#include "curses.h"
#include "mactrace.h"
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#define MAX_WINDOWS 8

static WINDOW  gWindows[MAX_WINDOWS];
static int     gUsed[MAX_WINDOWS];
static WINDOW  gStd;
static int     gPushback = -1;
static int     gCursorVisible = 1;

/* How the next wgetch should wait, in ticks; < 0 blocks. Set by
 * nodelay, halfdelay and wtimeout, and put back to blocking by
 * raw/cbreak -- which is how nano leaves half-delay mode. Declared up
 * here because halfdelay() below is defined before wgetch(). */
static long    gInputTicks = -1;

WINDOW *stdscr = &gStd;

/* ---- startup breadcrumbs -----------------------------------------
 *
 * nano's startup runs entirely inside nano's own source, which this
 * port does not modify -- so there is nowhere in it to put a marker.
 * What it DOES do is call this file, in a fixed order: terminal_init()
 * calls raw/nonl/noecho, window_init() calls newwin three times, then
 * curs_set, typeahead, and eventually wgetch. Tracing those entry
 * points therefore traces nano's startup from the outside, at the cost
 * of nothing in nano.
 *
 * ONCE ONLY, and that is the whole reason for the macro. Several of
 * these are called thousands of times while the first screen is drawn;
 * tracing every call would turn a breadcrumb trail into a log, and a
 * slow one, since each line is flushed to disk. The static flag is
 * per-call-site, which is exactly the granularity wanted: the first
 * time through is the startup, and every time after that is normal
 * running. See mactrace.h. */
#define TRACE_ONCE(label) do { \
        static int done_; \
        if (!done_) { done_ = 1; mtrace(label); } \
    } while (0)

/* Kept in step with the grid by initscr(). */
WINDOW *curscr = &gStd;   /* one grid: curscr and stdscr are it */
int COLS  = 80;
int LINES = 24;

/* ---- lifecycle ---------------------------------------------------- */

WINDOW *initscr(void) {
    int rows, cols;
    mtrace("initscr");
    /* The caller has already opened the screen layer on its window --
     * curses has no way to create one here, and inventing a window
     * would fight whatever frontend is hosting the program. */
    if (!scr_is_open()) return (WINDOW *)0;
    scr_size(&rows, &cols);
    gStd.begy = gStd.begx = 0;
    gStd.rows = rows;
    gStd.cols = cols;
    gStd.cury = gStd.curx = 0;
    gStd.attr = A_NORMAL;
    gStd.scroll_ok = 1;
    COLS = cols;
    LINES = rows;
    scr_clear();
    scr_refresh();
    mtrace("initscr done");
    return &gStd;
}

int endwin(void) { mtrace("endwin"); scr_clear(); scr_refresh(); return OK; }

WINDOW *newwin(int rows, int cols, int begy, int begx) {
    int i, srows, scols;
    scr_size(&srows, &scols);
    if (rows <= 0) rows = srows - begy;
    if (cols <= 0) cols = scols - begx;
    mtrace("newwin");
    for (i = 0; i < MAX_WINDOWS; i++) {
        if (gUsed[i]) continue;
        gUsed[i] = 1;
        gWindows[i].begy = begy;
        gWindows[i].begx = begx;
        gWindows[i].rows = rows;
        gWindows[i].cols = cols;
        gWindows[i].cury = gWindows[i].curx = 0;
        gWindows[i].attr = A_NORMAL;
        gWindows[i].scroll_ok = 0;
        return &gWindows[i];
    }
    return (WINDOW *)0;                    /* out of windows */
}

int delwin(WINDOW *w) {
    int i;
    for (i = 0; i < MAX_WINDOWS; i++)
        if (&gWindows[i] == w) { gUsed[i] = 0; return OK; }
    return ERR;
}

/* ---- writing ------------------------------------------------------ */

/* Places the screen cursor at a window-relative position, clipped to
 * the window. Clipping here rather than in every caller is what keeps
 * a window from scribbling over its neighbours. */
static void Seek(WINDOW *w, int y, int x) {
    if (y < 0) y = 0;
    if (x < 0) x = 0;
    if (y >= w->rows) y = w->rows - 1;
    if (x >= w->cols) x = w->cols - 1;
    w->cury = y;
    w->curx = x;
    scr_move(w->begy + y, w->begx + x);
}

int wmove(WINDOW *w, int y, int x) {
    if (!w) return ERR;
    Seek(w, y, x);
    return OK;
}

int waddch(WINDOW *w, int ch) {
    if (!w) return ERR;
    scr_attr(w->attr);
    if (ch == '\n') {
        if (w->cury + 1 < w->rows) Seek(w, w->cury + 1, 0);
        else Seek(w, w->cury, 0);
        return OK;
    }
    if (w->curx >= w->cols) return OK;     /* clipped, not wrapped */
    scr_move(w->begy + w->cury, w->begx + w->curx);
    scr_putc((char)ch);
    w->curx++;
    return OK;
}

int waddstr(WINDOW *w, const char *s) {
    if (!w || !s) return ERR;
    while (*s) waddch(w, (unsigned char)*s++);
    return OK;
}

int mvwaddstr(WINDOW *w, int y, int x, const char *s) {
    if (wmove(w, y, x) == ERR) return ERR;
    return waddstr(w, s);
}

int wprintw(WINDOW *w, const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    return waddstr(w, buf);
}

int mvwaddch(WINDOW *w, int y, int x, int ch) {
    if (wmove(w, y, x) == ERR) return ERR;
    return waddch(w, ch);
}

/* waddnstr stops at n characters OR at the terminator, whichever comes
 * first; n < 0 means "the whole string". */
int waddnstr(WINDOW *w, const char *s, int n) {
    int i = 0;
    if (!w || !s) return ERR;
    while (s[i] && (n < 0 || i < n)) waddch(w, (unsigned char)s[i++]);
    return OK;
}

int mvwaddnstr(WINDOW *w, int y, int x, const char *s, int n) {
    if (wmove(w, y, x) == ERR) return ERR;
    return waddnstr(w, s, n);
}

int mvwprintw(WINDOW *w, int y, int x, const char *fmt, ...) {
    char buf[512];
    va_list ap;
    if (wmove(w, y, x) == ERR) return ERR;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    return waddstr(w, buf);
}

/* Scrolls a window's contents by n lines. Implemented by moving rows
 * within the window's own bounds -- the screen layer scrolls the whole
 * grid, which would drag the neighbouring windows with it. */
/* A REAL scroll of the window's rows.
 *
 * This used to walk the region calling scr_move and copying nothing,
 * then ask for a repaint -- on the reasoning that the caller would
 * redraw anyway. It does not. nano scrolls midwin by one line and then
 * draws ONLY the newly exposed line, because it believes the other
 * rows have moved. They had not, so the repaint put the old text back
 * and the display filled with lines in the wrong order: text that
 * should have scrolled off stayed on screen and new text landed on top
 * of it. */
int wscrl(WINDOW *w, int n) {
    int sy, sx;
    if (!w || n == 0) return OK;
    scr_get_cursor(&sy, &sx);
    scr_scroll(w->begy, w->begy + w->rows - 1, n);
    scr_move(sy, sx);
    return OK;
}

int isendwin(void) { return scr_is_open() ? FALSE : TRUE; }

/* No timer, so a delay cannot be honoured; wgetch simply blocks. */
/* Wait up to `tenths` tenths of a second, then report ERR. nano uses
 * this to blank a status message after a pause without freezing. */
int halfdelay(int tenths) { gInputTicks = (long)tenths * 6L; return OK; }

int wclrtoeol(WINDOW *w) {
    int x;
    if (!w) return ERR;
    scr_attr(A_NORMAL);
    for (x = w->curx; x < w->cols; x++) {
        scr_move(w->begy + w->cury, w->begx + x);
        scr_putc(' ');
    }
    scr_move(w->begy + w->cury, w->begx + w->curx);
    return OK;
}

int wclrtobot(WINDOW *w) {
    int y, x, sy = w->cury, sx = w->curx;
    if (!w) return ERR;
    wclrtoeol(w);
    scr_attr(A_NORMAL);
    for (y = w->cury + 1; y < w->rows; y++)
        for (x = 0; x < w->cols; x++) {
            scr_move(w->begy + y, w->begx + x);
            scr_putc(' ');
        }
    Seek(w, sy, sx);
    return OK;
}

int werase(WINDOW *w) {
    if (!w) return ERR;
    Seek(w, 0, 0);
    return wclrtobot(w);
}

/* ---- attributes --------------------------------------------------- */

int wattron(WINDOW *w, int a)  { if (!w) return ERR; w->attr |= a;  return OK; }
int wattroff(WINDOW *w, int a) { if (!w) return ERR; w->attr &= ~a; return OK; }
int wattrset(WINDOW *w, int a) { if (!w) return ERR; w->attr = a;   return OK; }

/* ---- refresh ------------------------------------------------------ */

/* wnoutrefresh stages, doupdate draws. There is one shared grid, so
 * writing has already updated it; staging is therefore a no-op and
 * doupdate is the single flush. That is exactly the behaviour the
 * wnoutrefresh/doupdate idiom asks for, and it means a program that
 * refreshes several windows before updating paints once. */
int wnoutrefresh(WINDOW *w) { (void)w; return OK; }
int doupdate(void)          { scr_refresh(); return OK; }
int wrefresh(WINDOW *w)     { (void)w; scr_refresh(); return OK; }
int refresh(void)           { scr_refresh(); return OK; }

int wredrawln(WINDOW *w, int beg, int num) {
    (void)w; (void)beg; (void)num;
    scr_invalidate();
    return OK;
}
int touchwin(WINDOW *w) { (void)w; scr_invalidate(); return OK; }

/* ---- input -------------------------------------------------------- */

int ungetch(int ch) { gPushback = ch; return OK; }

int wgetch(WINDOW *w) {
    int c;
    (void)w;
    if (gPushback >= 0) { c = gPushback; gPushback = -1; return c; }
    TRACE_ONCE("wgetch: painting the first screen");
    scr_refresh();                          /* show the caret first */
    TRACE_ONCE("wgetch: waiting for the first key");
    c = scr_getkey_timeout(gInputTicks);
    /* SCR_KEY_NONE is -1 and so is ERR, but say so explicitly rather
     * than lean on the two constants happening to agree. */
    return (c == SCR_KEY_NONE) ? ERR : c;
}
int getch(void) { return wgetch(stdscr); }

/* Accepted and ignored: the screen layer is always in the equivalent
 * of raw, keypad-on, no-echo mode -- there is no line discipline to
 * configure. Returning OK rather than ERR matters: a curses program
 * that gets ERR from cbreak() may decide the terminal is unusable. */
int keypad(WINDOW *w, int on)   { TRACE_ONCE("keypad"); (void)w; (void)on; return OK; }
/* These three were "accepted and ignored", and that was the bug behind
 * an editor that appeared to be one keystroke behind everything you
 * typed. nano turns nodelay ON and then reads until the read FAILS, to
 * pick up the rest of an escape sequence; with a read that always
 * blocks, that loop held each keystroke hostage until the next one
 * arrived. They have to be real. */
int nodelay(WINDOW *w, int on) {
    (void)w;
    gInputTicks = on ? 0 : -1;
    return OK;
}

/* curses measures this one in milliseconds: negative blocks, zero
 * polls, positive waits. Ticks are 60ths of a second. */
int wtimeout(WINDOW *w, int d) {
    (void)w;
    if (d < 0)       gInputTicks = -1;
    else if (d == 0) gInputTicks = 0;
    else             gInputTicks = ((long)d * 60L) / 1000L;
    return OK;
}

/* raw() and cbreak() restore blocking input. nano relies on exactly
 * that to leave half-delay mode -- see winio.c, "Leave half-delay
 * mode: raw();" -- so this is load bearing, not tidying. */
int raw(void)      { TRACE_ONCE("raw");    gInputTicks = -1; return OK; }
int cbreak(void)   { TRACE_ONCE("cbreak"); gInputTicks = -1; return OK; }
int noecho(void)   { TRACE_ONCE("noecho"); return OK; }
int nonl(void)     { TRACE_ONCE("nonl");   return OK; }
int typeahead(int fd) { TRACE_ONCE("typeahead"); (void)fd; return OK; }
int flushinp(void) { gPushback = -1; return OK; }
int scrollok(WINDOW *w, int on) { if (w) w->scroll_ok = on; return OK; }
/* The flag used to be tracked here and never acted on, so nano hid the
 * cursor while repainting and it stayed on screen -- an inverted cell
 * sitting in the middle of the text. */
int curs_set(int v) {
    int old = gCursorVisible;
    TRACE_ONCE("curs_set");
    gCursorVisible = v;
    scr_show_cursor(v != 0);
    return old;
}

int beep(void) { return OK; }              /* SysBeep is more startling than useful */

/* A real pause now. Returning at once was NOT harmless: nano calls
 * napms(1200) to hold a status message on screen long enough to read,
 * and every one of them flashed past instead. */
void napms(int ms) { scr_napms(ms); }

/* ---- colour ------------------------------------------------------- */

/* FALSE is the honest answer on a machine with no Color QuickDraw, and
 * a curses program must cope with a monochrome terminal. The setup
 * calls succeed so a program that calls them unconditionally is not
 * derailed; they simply have nothing to do. */
int has_colors(void)        { return FALSE; }
int start_color(void)       { return OK; }
int init_pair(short p, short f, short b) { (void)p;(void)f;(void)b; return OK; }
int use_default_colors(void) { return OK; }
