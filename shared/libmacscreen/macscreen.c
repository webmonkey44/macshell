/*
 * macscreen.c -- see macscreen.h.
 *
 * Original to this project; permissive licence so GPL code may link it.
 */

#include "macscreen.h"
#include "mactrace.h"

#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Fonts.h>
#include <Menus.h>

#include <string.h>
#include <stdio.h>
#include <stdarg.h>

/* Classic QuickDraw colours -- original QuickDraw, safe on a 68000. */
#define QD_BLACK 33
#define QD_WHITE 30

#ifndef inGrow
#define inGrow 5
#endif

typedef struct { char ch; unsigned char attr; } Cell;

static WindowPtr gWin;
static Cell      gGrid[SCR_MAX_ROWS][SCR_MAX_COLS];
static char      gDirty[SCR_MAX_ROWS];
static int       gRows, gCols;
static int       gCurRow, gCurCol;
static int       gAttr;
static int       gOpen;
static int       gCellW, gCellH, gAscent;
static int       gQuit;

/* Cursor state. Declared with the other globals rather than beside
 * DrawCursor because scr_invalidate(), defined earlier in the file,
 * has to clear gCurDrawn. See the note on DrawCursor for why an
 * XOR-drawn cursor needs to remember where it was put. */
static int       gCurDrawn;            /* is a cursor inverted on screen? */
static int       gDrawnRow, gDrawnCol;
static int       gCursorOn = 1;

/* ---- geometry ----------------------------------------------------- */

static void MeasureFont(void) {
    FontInfo fi;
    SetPort(gWin);
    GetFontInfo(&fi);
    gAscent = fi.ascent;
    gCellH = fi.ascent + fi.descent + fi.leading;
    if (gCellH < 1) gCellH = 1;
    /* Monospaced by assumption: the caller sets a fixed-pitch font.
     * widMax is the right measure even so -- it is the widest glyph,
     * and in a monospaced font every glyph is that wide. */
    gCellW = fi.widMax;
    if (gCellW < 1) gCellW = 1;
}

static void ComputeSize(void) {
    Rect r;
    MeasureFont();
    r = gWin->portRect;
    gCols = (r.right - r.left) / gCellW;
    gRows = (r.bottom - r.top) / gCellH;
    if (gCols < 1) gCols = 1;
    if (gRows < 1) gRows = 1;
    /* Bigger than the grid: shrink the window to it, so the last row
     * (nano's key bar) is at the bottom of the window, not in the
     * middle with blank space below. */
    if (gCols > SCR_MAX_COLS || gRows > SCR_MAX_ROWS) {
        if (gCols > SCR_MAX_COLS) gCols = SCR_MAX_COLS;
        if (gRows > SCR_MAX_ROWS) gRows = SCR_MAX_ROWS;
        SizeWindow(gWin, (short)(gCols * gCellW), (short)(gRows * gCellH), true);
    }
}

/* ---- lifecycle ---------------------------------------------------- */

int scr_open(void *window) {
    if (!window) return -1;
    mtrace("scr_open: measuring the font");
    gWin = (WindowPtr)window;
    ComputeSize();
    gAttr = SCR_NORMAL;
    gQuit = 0;
    gOpen = 1;
    scr_clear();
    mtrace("scr_open: grid ready");
    return 0;
}

void scr_close(void) { gOpen = 0; gWin = NULL; }
int  scr_is_open(void) { return gOpen; }

void scr_size(int *rows, int *cols) {
    if (rows) *rows = gRows;
    if (cols) *cols = gCols;
}

void scr_move(int row, int col) {
    if (row < 0) row = 0;
    if (col < 0) col = 0;
    if (row >= gRows) row = gRows - 1;
    if (col >= gCols) col = gCols - 1;
    gCurRow = row;
    gCurCol = col;
}

void scr_get_cursor(int *row, int *col) {
    if (row) *row = gCurRow;
    if (col) *col = gCurCol;
}

void scr_attr(int attr) { gAttr = attr; }

/* ---- writing ------------------------------------------------------ */

/* Scrolls the grid up one row. The grid is small enough that moving it
 * wholesale is cheaper than the bookkeeping to avoid it, and every row
 * has to be redrawn either way. */
static void BlankRow(int r) {
    int c;
    for (c = 0; c < gCols; c++) {
        gGrid[r][c].ch = ' ';
        gGrid[r][c].attr = SCR_NORMAL;
    }
    gDirty[r] = 1;
}

/* Scrolls rows [top, bottom] by `lines`: positive moves the text UP,
 * negative moves it down. Rows uncovered at the far end are blanked.
 *
 * A REGION, not the whole screen, because a full-screen program scrolls
 * only its text area -- nano scrolls midwin and leaves its title line
 * and its two key-bar lines where they are. */
void scr_scroll(int top, int bottom, int lines) {
    int r;

    if (!gOpen || lines == 0) return;
    if (top < 0) top = 0;
    if (bottom > gRows - 1) bottom = gRows - 1;
    if (top > bottom) return;

    if (lines >= bottom - top + 1 || -lines >= bottom - top + 1) {
        for (r = top; r <= bottom; r++) BlankRow(r);
        return;
    }

    if (lines > 0) {
        for (r = top; r + lines <= bottom; r++) {
            memcpy(gGrid[r], gGrid[r + lines], (size_t)gCols * sizeof(Cell));
            gDirty[r] = 1;
        }
        for (r = bottom - lines + 1; r <= bottom; r++) BlankRow(r);
    } else {
        for (r = bottom; r + lines >= top; r--) {
            memcpy(gGrid[r], gGrid[r + lines], (size_t)gCols * sizeof(Cell));
            gDirty[r] = 1;
        }
        for (r = top; r < top - lines; r++) BlankRow(r);
    }
}

static void ScrollUp(void) { scr_scroll(0, gRows - 1, 1); }

void scr_putc(char c) {
    if (!gOpen) return;
    if (c == '\n') {
        gCurCol = 0;
        if (++gCurRow >= gRows) { gCurRow = gRows - 1; ScrollUp(); }
        return;
    }
    if (c == '\r') { gCurCol = 0; return; }
    if (c == '\b') { if (gCurCol > 0) gCurCol--; return; }
    if (c == '\t') {
        int n = 8 - (gCurCol % 8);
        while (n-- > 0) scr_putc(' ');
        return;
    }
    if (c < 32) return;                    /* other controls: ignored */

    gGrid[gCurRow][gCurCol].ch = c;
    gGrid[gCurRow][gCurCol].attr = (unsigned char)gAttr;
    gDirty[gCurRow] = 1;

    if (++gCurCol >= gCols) {
        gCurCol = 0;
        if (++gCurRow >= gRows) { gCurRow = gRows - 1; ScrollUp(); }
    }
}

void scr_puts(const char *s) { while (s && *s) scr_putc(*s++); }

void scr_printf(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    scr_puts(buf);
}

/* ---- clearing ----------------------------------------------------- */

static void ClearRange(int row, int from, int to) {
    int c;
    for (c = from; c < to && c < gCols; c++) {
        gGrid[row][c].ch = ' ';
        gGrid[row][c].attr = SCR_NORMAL;
    }
    gDirty[row] = 1;
}

void scr_clear(void) {
    int r;
    for (r = 0; r < gRows; r++) ClearRange(r, 0, gCols);
    gCurRow = gCurCol = 0;
}

void scr_clear_eol(void) { ClearRange(gCurRow, gCurCol, gCols); }

void scr_clear_eos(void) {
    int r;
    ClearRange(gCurRow, gCurCol, gCols);
    for (r = gCurRow + 1; r < gRows; r++) ClearRange(r, 0, gCols);
}

void scr_invalidate(void) {
    int r;
    for (r = 0; r < gRows; r++) gDirty[r] = 1;
    /* Every row is about to be repainted, so whatever cell the cursor
     * had inverted is going with it. Saying so here stops the next
     * refresh from "erasing" a cursor that no longer exists and
     * inverting an innocent cell instead. This also covers the update
     * event, where BeginUpdate has already blanked the region. */
    gCurDrawn = 0;
}

/* ---- drawing ------------------------------------------------------ */

/* Draws one row as runs of equal attribute. Per-cell drawing would be
 * far slower: DrawText once per run rather than once per character. */
static void DrawRow(int row) {
    int c = 0;
    int y = row * gCellH + gAscent;

    while (c < gCols) {
        unsigned char attr = gGrid[row][c].attr;
        int start = c;
        char run[SCR_MAX_COLS + 1];
        int n = 0;
        Rect box;

        while (c < gCols && gGrid[row][c].attr == attr)
            run[n++] = gGrid[row][c++].ch;
        run[n] = '\0';

        box.left   = (short)(start * gCellW);
        box.right  = (short)(c * gCellW);
        box.top    = (short)(row * gCellH);
        box.bottom = (short)((row + 1) * gCellH);

        if (attr & SCR_INVERSE) {
            ForeColor(QD_BLACK);
            PaintRect(&box);
            ForeColor(QD_WHITE);
        } else {
            ForeColor(QD_WHITE);
            EraseRect(&box);
            ForeColor(QD_BLACK);
        }

        TextFace((attr & SCR_BOLD ? bold : 0) |
                 (attr & SCR_UNDERLINE ? underline : 0));
        MoveTo((short)(start * gCellW), (short)y);
        DrawText(run, 0, n);
        TextFace(0);
    }
    ForeColor(QD_BLACK);
}

/* The cursor is drawn as an inverted cell rather than a blinking caret:
 * there is no timer here, and a full-screen editor wants to see where
 * it is, not watch it flash. */
/* The cursor is an INVERTED CELL, which means it is drawn by XOR and
 * therefore has to be undrawn the same way. Tracking where it was last
 * put is the whole point of gCurDrawn/gDrawnRow/gDrawnCol.
 *
 * This used to be a bare InvertRect on every scr_refresh(), with
 * nothing erasing the previous one. Two things went wrong, and both
 * were visible immediately on real hardware:
 *
 *   - refreshing twice at one position inverted the same cell twice,
 *     so the cursor vanished -- it appeared to "blink" as the caller
 *     refreshed
 *   - moving the cursor left the old cell inverted forever unless its
 *     row happened to be redrawn, so typing scattered black blocks
 *     across the text
 */
static void InvertCell(int row, int col) {
    Rect box;
    box.left   = (short)(col * gCellW);
    box.right  = (short)((col + 1) * gCellW);
    box.top    = (short)(row * gCellH);
    box.bottom = (short)((row + 1) * gCellH);
    InvertRect(&box);
}

static void EraseCursor(void) {
    if (!gCurDrawn) return;
    InvertCell(gDrawnRow, gDrawnCol);
    gCurDrawn = 0;
}

static void DrawCursor(void) {
    if (!gCursorOn || gCurDrawn) return;
    InvertCell(gCurRow, gCurCol);
    gDrawnRow = gCurRow;
    gDrawnCol = gCurCol;
    gCurDrawn = 1;
}

/* nano hides the cursor while it paints, and showed it anyway: the
 * curses layer tracked the flag and had no way to say so down here. */
void scr_show_cursor(int on) {
    if (on == gCursorOn) return;
    gCursorOn = on;
    if (!on && gOpen && gWin) { SetPort(gWin); EraseCursor(); }
}

void scr_refresh(void) {
    int r, anyDirty = 0;
    if (!gOpen || !gWin) return;

    for (r = 0; r < gRows; r++) if (gDirty[r]) { anyDirty = 1; break; }

    /* Nothing to redraw and the cursor is already where it belongs:
     * touch nothing.
     *
     * This matters now that input polling is real. nano's drain loop
     * calls wgetch repeatedly, and every wgetch refreshes -- so
     * without this the cursor cell would be inverted and re-inverted
     * many times a second. That is invisible on fast hardware and a
     * flicker on a 68000. */
    if (!anyDirty && gCursorOn && gCurDrawn &&
        gDrawnRow == gCurRow && gDrawnCol == gCurCol)
        return;

    SetPort(gWin);
    /* Undraw first. A dirty row would wipe the inverted cell anyway,
     * but a row that is NOT redrawn keeps it, and that is the leftover
     * black block. Erasing unconditionally covers both. */
    EraseCursor();
    for (r = 0; r < gRows; r++) {
        if (!gDirty[r]) continue;
        DrawRow(r);
        gDirty[r] = 0;
    }
    DrawCursor();
}

/* ---- input -------------------------------------------------------- */

/* Maps the arrow and editing keys.
 *
 * ONLY SAFE WHEN NO CONTROL-ISH MODIFIER IS HELD, and that caveat is
 * the whole reason scr_getkey checks the modifiers first. On Classic
 * Mac OS a navigation key and a Control chord are THE SAME CHARACTER
 * CODE: Home and Control-A are both 0x01, Page Up and Control-K are
 * both 0x0B, End and Control-D are both 0x04. Nothing in the character
 * code distinguishes them -- only ev.modifiers does.
 *
 * This function used to be called unconditionally, which meant nano's
 * ^K (cut line, one of its most-used commands) arrived as Page Up and
 * ^L as Page Down. That bug was independent of the Control key being
 * reachable at all: it would have bitten on an ADB keyboard too. */
static int MapKey(char c) {
    switch ((unsigned char)c) {
        case 0x1C: return SCR_KEY_LEFT;
        case 0x1D: return SCR_KEY_RIGHT;
        case 0x1E: return SCR_KEY_UP;
        case 0x1F: return SCR_KEY_DOWN;
        case 0x01: return SCR_KEY_HOME;
        case 0x04: return SCR_KEY_END;
        case 0x0B: return SCR_KEY_PGUP;
        case 0x0C: return SCR_KEY_PGDN;
        case 0x7F: return SCR_KEY_DELETE;
        default:   return (unsigned char)c;
    }
}

/* Virtual key code -> the letter printed on the key.
 *
 * BY KEYCODE, NOT CHARACTER CODE, and that is essential for Option.
 * The Mac translates Option-chords through the KCHR resource into
 * accented characters and symbols -- Option-O is 'oslash', Option-A is
 * 'aring' -- and Option-E, -U, -I, -N and -` are DEAD KEYS that produce
 * no character at all until the next keystroke. Reading the character
 * code for an Option chord therefore gets a glyph, or nothing.
 *
 * The virtual key code is the physical key and is untouched by any of
 * that, so it is what the chord is decoded from. The layout below is
 * the standard Apple one, unchanged from the M0110 through every ADB
 * keyboard. */
static char VKeyToChar(unsigned char vk) {
    switch (vk) {
        case 0x00: return 'a';  case 0x0B: return 'b';  case 0x08: return 'c';
        case 0x02: return 'd';  case 0x0E: return 'e';  case 0x03: return 'f';
        case 0x05: return 'g';  case 0x04: return 'h';  case 0x22: return 'i';
        case 0x26: return 'j';  case 0x28: return 'k';  case 0x25: return 'l';
        case 0x2E: return 'm';  case 0x2D: return 'n';  case 0x1F: return 'o';
        case 0x23: return 'p';  case 0x0C: return 'q';  case 0x0F: return 'r';
        case 0x01: return 's';  case 0x11: return 't';  case 0x20: return 'u';
        case 0x09: return 'v';  case 0x0D: return 'w';  case 0x07: return 'x';
        case 0x10: return 'y';  case 0x06: return 'z';
        /* nano reaches for these too: ^\ is Replace, ^[ is Escape --
         * which is how its Meta commands are entered -- and ^Space
         * sets the mark. */
        case 0x2A: return '\\'; case 0x21: return '[';  case 0x1E: return ']';
        case 0x31: return ' ';
        default:   return 0;
    }
}

/* The chord a control-ish modifier produces. Control-A is 1, Control-Z
 * is 26, and the four after Z follow the same ASCII arithmetic;
 * Control-Space is NUL, as it is on every terminal. */
static int ControlCodeFor(unsigned char vk) {
    char c = VKeyToChar(vk);
    if (c == 0)   return -1;
    if (c == ' ') return 0;
    if (c >= 'a' && c <= 'z') return c - 'a' + 1;
    if (c == '[')  return 0x1B;
    if (c == '\\') return 0x1C;
    if (c == ']')  return 0x1D;
    return -1;
}

/* Which modifiers stand in for Control. Option and the real Control
 * key both, by default -- see the note in macscreen.h for why Command
 * is not among them until asked for. */
static int gCtlMods = SCR_CTLMOD_CONTROL | SCR_CTLMOD_OPTION;

void scr_set_ctlmods(int mask) { gCtlMods = mask; }
int  scr_get_ctlmods(void)     { return gCtlMods; }

/* Keys pushed ahead of the keyboard, so a menu item can stand for a
 * chord. Small on purpose: nothing here ever queues more than one. */
/* Large enough for a whole pathname, because that is what the biggest
 * caller needs: a file-open dialog answers the hosted program's own
 * filename prompt by typing into it. */
#define INJECT_MAX 320
static int gInject[INJECT_MAX];
static int gInjectN;

int scr_inject_key(int key) {
    if (gInjectN >= INJECT_MAX) return 0;
    gInject[gInjectN++] = key;
    return 1;
}

/* All or nothing: a half-typed pathname would be worse than none, so
 * this refuses rather than truncate. */
int scr_inject_string(const char *s) {
    int n = 0;
    const char *p;
    if (!s) return 0;
    for (p = s; *p; p++) n++;
    if (gInjectN + n > INJECT_MAX) return 0;
    for (p = s; *p; p++) gInject[gInjectN++] = (unsigned char)*p;
    return 1;
}

static int TakeInjected(void) {
    int i, k;
    if (gInjectN <= 0) return -1;
    k = gInject[0];
    for (i = 1; i < gInjectN; i++) gInject[i - 1] = gInject[i];
    gInjectN--;
    return k;
}

static void (*gMenuHook)(long menuResult);

void scr_set_menu_hook(void (*hook)(long menuResult)) { gMenuHook = hook; }

static int gCloseKey;    /* 0 = return SCR_KEY_QUIT, the default */

void scr_set_close_key(int key) { gCloseKey = key; }

static void (*gIdleHook)(void);

void scr_set_idle_hook(void (*hook)(void)) { gIdleHook = hook; }

/* Hand a menu result to the application, then unhighlight the title --
 * the Toolbox leaves it lit and it is the caller's job to clear it. */
static void DispatchMenu(long sel) {
    if (sel && gMenuHook) gMenuHook(sel);
    HiliteMenu(0);
}

/* maxTicks < 0 blocks; 0 polls once and returns; > 0 waits that long.
 * Returns SCR_KEY_NONE when the wait expired with nothing to report.
 *
 * THE TIMEOUT IS NOT A LUXURY. A curses program drains the keyboard
 * with a non-blocking read: nano sets nodelay(), then loops on wgetch()
 * until it answers ERR, to collect the rest of an escape sequence. With
 * only a blocking read underneath, that loop waits for a key that is
 * not coming -- so nano sat holding each keystroke until the NEXT one
 * arrived, always one behind, and a prompt drawn after a command never
 * appeared to accept anything. */
int scr_getkey_timeout(long maxTicks) {
    EventRecord ev;
    long deadline = TickCount() + (maxTicks > 0 ? maxTicks : 0);

    if (!gOpen) return SCR_KEY_QUIT;
    if (gIdleHook) gIdleHook();
    while (!gQuit) {
        int pending = TakeInjected();
        if (pending >= 0) return pending;

        if (maxTicks >= 0 && TickCount() >= deadline) {
            /* One poll of the queue before giving up, so a key already
             * waiting is never missed by a zero-length timeout. */
            if (!WaitNextEvent(everyEvent, &ev, 0L, NULL))
                return SCR_KEY_NONE;
        } else if (!WaitNextEvent(everyEvent, &ev, maxTicks < 0 ? 10L : 1L, NULL)) {
            continue;
        }

        switch (ev.what) {
        case keyDown:
        case autoKey: {
            unsigned char ch = (unsigned char)(ev.message & charCodeMask);
            unsigned char vk = (unsigned char)((ev.message & keyCodeMask) >> 8);
            long          md = ev.modifiers;
            int held = 0;

            if (md & controlKey) held |= SCR_CTLMOD_CONTROL;
            if (md & optionKey)  held |= SCR_CTLMOD_OPTION;
            if (md & cmdKey)     held |= SCR_CTLMOD_COMMAND;

            /* Command is offered to the menu bar first, and if no item
             * claims it, falls through and acts as a Control stand-in
             * like any other modifier.
             *
             * THE FALLTHROUGH IS THE POINT. Menus can only ever cover a
             * handful of a curses program's chords, and on an emulator
             * that maps the host's Alt key onto Command -- which is
             * where a Mac keyboard puts it, so emulators commonly do --
             * Command may be the ONLY modifier the user can actually
             * send. Swallowing every unmatched Command chord would then
             * leave most of the program unreachable. With this, ^A, ^E,
             * ^Y and the rest work off Command even though no menu
             * mentions them. */
            if ((md & cmdKey) && !(gCtlMods & SCR_CTLMOD_COMMAND)) {
                long sel = gMenuHook ? MenuKey((short)ch) : 0;
                if (sel && ((sel >> 16) & 0xFFFF)) {
                    DispatchMenu(sel);
                    break;          /* injected key, if any, next time round */
                }
                HiliteMenu(0);      /* MenuKey lit nothing, but be sure */
                {
                    int code = ControlCodeFor(vk);
                    if (code >= 0) return code;
                }
                break;
            }

            if (held & gCtlMods) {
                int code = ControlCodeFor(vk);
                if (code >= 0) return code;
                /* A chord on a key with no control code -- a digit, or
                 * punctuation we do not map. Fall through and let the
                 * plain character stand rather than swallowing it. */
            }

            /* No control-ish modifier: a navigation key really is one.
             * See the warning on MapKey. */
            return MapKey((char)ch);
        }

        case updateEvt:
            if ((WindowPtr)ev.message == gWin) {
                BeginUpdate(gWin);
                SetPort(gWin);
                scr_invalidate();
                scr_refresh();
                EndUpdate(gWin);
            }
            break;

        case mouseDown: {
            WindowPtr w;
            short part = FindWindow(ev.where, &w);
            if (part == inMenuBar && gMenuHook) {
                DispatchMenu(MenuSelect(ev.where));
            } else if (part == inGoAway && w == gWin) {
                if (TrackGoAway(gWin, ev.where))
                    return gCloseKey ? gCloseKey : SCR_KEY_QUIT;
            } else if (part == inDrag && w == gWin) {
                Rect b = qd.screenBits.bounds;
                DragWindow(gWin, ev.where, &b);
            }
            break;
        }
        default:
            break;
        }
    }
    return SCR_KEY_QUIT;
}

int scr_getkey(void) { return scr_getkey_timeout(-1); }

/* A real delay, pumping update events so the window stays painted.
 *
 * KEYSTROKES ARE DELIBERATELY LEFT IN THE QUEUE: the event mask below
 * excludes keyDown and autoKey, so a key pressed during the pause is
 * still there afterwards. nano calls napms(1200) to hold a message on
 * screen long enough to read, and swallowing whatever the user typed
 * over it would be worse than not pausing at all.
 *
 * This used to return immediately, which made every status message
 * flash past unread. */
void scr_napms(int ms) {
    EventRecord ev;
    long deadline;

    if (ms <= 0 || !gOpen) return;
    deadline = TickCount() + ((long)ms * 60L) / 1000L;

    while (TickCount() < deadline && !gQuit) {
        if (WaitNextEvent(everyEvent & ~(keyDownMask | autoKeyMask),
                          &ev, 1L, NULL)) {
            if (ev.what == updateEvt && (WindowPtr)ev.message == gWin) {
                BeginUpdate(gWin);
                SetPort(gWin);
                scr_invalidate();
                scr_refresh();
                EndUpdate(gWin);
            }
        }
    }
}
