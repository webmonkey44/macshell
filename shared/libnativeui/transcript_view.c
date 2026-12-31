/*
 * transcript_view.c -- see transcript_view.h for the design rationale
 * (plain line buffer + manual QuickDraw drawing instead of TextEdit).
 */

#include "transcript_view.h"
#include "shcolor.h"
#include <string.h>

#ifdef MAC_PORT

/* Control Manager part-code/procID constants -- present in Universal
 * Interfaces' Controls.h on most configurations, but not exposed by
 * every toolchain copy (see adventureNative.c's history for the same
 * issue). Values verified against Inside Macintosh: Macintosh
 * Toolbox Essentials, Control Manager chapter -- stable since
 * System 1. */
#ifndef inUpButton
#define inUpButton 20
#endif
#ifndef inDownButton
#define inDownButton 21
#endif
#ifndef inPageUp
#define inPageUp 22
#endif
#ifndef inPageDown
#define inPageDown 23
#endif
#ifndef inThumb
#define inThumb 129
#endif

/* Scrollback capacity. These directly determine the app's static
 * memory footprint (TV_MAX_LINES * TV_MAX_LINE_LEN bytes), which in
 * turn determines the 'SIZE' resource partition the app needs to
 * launch. 400 x 128 = 50KB, comfortable on a classic Mac. An earlier
 * revision used 2000 x 256 = 500KB, which forced users to raise the
 * app's memory partition to 1-2MB just to launch -- don't raise these
 * without also raising 'SIZE' in each native frontend's .r file. */
#define TV_MAX_LINES     400
#define TV_MAX_LINE_LEN  128
#define TV_TRIM_BATCH    (TV_MAX_LINES / 5)  /* discard the oldest 20% once full */

static char gLines[TV_MAX_LINES][TV_MAX_LINE_LEN];
static int  gLineCount = 0;
static int  gScrollTop = 0;

/* The open line: text after the last line break. It is shown at once
 * (prompts have no newline) but stays open, so the next append
 * continues it instead of starting a new line. gOpenRows = rows it
 * fills now; they are taken back and wrapped again on the next append. */
static char gOpenText[TV_MAX_LINE_LEN * 4];
static int  gOpenRows = 0;

static WindowPtr     gTVWindow;
static Rect           gTVRect;
static ControlHandle gTVScrollBar;

/* Appearance. Applied by the widget before every measure and draw, so
 * the port's state when we are called does not matter. */
/* Zero means "not chosen yet"; TV_Init captures whatever font the
 * frontend has already set on the port. The widget deliberately does
 * NOT name a font constant: doing so needed <Fonts.h>, which this file
 * never included -- it compiled only because a test stub happened to
 * define `monaco` elsewhere. Capturing the frontend's choice is also
 * better behaviour, since the frontend is what decides the look. */
static short gTVFontNum;
static short gTVFontSize;
static int   gTVInverse;

/* Classic QuickDraw colour constants. Original QuickDraw, not Color QD. */
#define QD_BLACK    33
#define QD_YELLOW   69
#define QD_MAGENTA 137
#define QD_RED     205
#define QD_CYAN    273
#define QD_GREEN   341
#define QD_BLUE    409
#define QD_WHITE   30

/* Erases to the transcript's background. EraseRect uses the port's
 * BACK colour, so inverse video needs that set -- erasing with the
 * default would leave white gaps behind black rows. */
static void TVErase(const Rect *r) {
    if (gTVInverse) {
        BackColor(QD_BLACK);
        EraseRect(r);
        BackColor(QD_WHITE);   /* leave the port as we found it */
    } else {
        EraseRect(r);
    }
}

static void TVApplyFont(void) {
    /* Before TV_Init, or if a frontend never set one, leave the port's
     * own font alone rather than forcing an arbitrary choice. */
    if (gTVFontNum > 0)  TextFont(gTVFontNum);
    if (gTVFontSize > 0) TextSize(gTVFontSize);
}

void TV_SetFont(short fontNum, short size) {
    if (fontNum >= 0) gTVFontNum = fontNum;
    if (size > 0)     gTVFontSize = size;
    TVApplyFont();
}
short TV_GetFontNum(void)  { return gTVFontNum; }
short TV_GetFontSize(void) { return gTVFontSize; }

void TV_SetInverse(int on) { gTVInverse = on ? 1 : 0; }
int  TV_GetInverse(void)   { return gTVInverse; }

/* ---- ANSI attributes -------------------------------------------------
 *
 * The shell emits ANSI SGR escapes, and this widget now honours them --
 * the one RetroConsole feature genuinely worth having here.
 *
 * The important trick is RetroConsole's: attributes go to TextFace(),
 * not to colour. Bold, italic and underline are Font Manager calls that
 * work perfectly on a black-and-white Macintosh Plus, so styled output
 * is readable on the oldest machine this project targets. Colour goes
 * through ForeColor(), which is ORIGINAL QuickDraw -- present since the
 * 64K ROM, safe on a 68000, and simply drawing black on a 1-bit screen.
 * Nothing here needs Color QuickDraw, so nothing here can bomb.
 *
 * It costs no memory: the escapes stay inline in the line buffer that
 * already exists, and are parsed at draw time by shcolor.c, which the
 * project already carries. There is no per-cell attribute array of the
 * kind RetroConsole keeps -- that is the part that would have been
 * expensive, and a line-driven transcript does not need it.
 */


/* Foreground AND background, because a prompt of "white on black" is
 * two attributes at once and a single code cannot say both. The
 * background matters more here than elsewhere: on a machine with no
 * Color QuickDraw these all collapse to black and white, which is
 * exactly the pair most people want a prompt drawn in. */
static short SGRToQD(int sgr, short dflt) {
    switch (sgr) {
        case SHC_RED:     case SHC_BG_RED:     return QD_RED;
        case SHC_GREEN:   case SHC_BG_GREEN:   return QD_GREEN;
        case SHC_YELLOW:  case SHC_BG_YELLOW:  return QD_YELLOW;
        case SHC_BLUE:    case SHC_BG_BLUE:    return QD_BLUE;
        case SHC_MAGENTA: case SHC_BG_MAGENTA: return QD_MAGENTA;
        case SHC_CYAN:    case SHC_BG_CYAN:    return QD_CYAN;
        case SHC_WHITE:   case SHC_BG_WHITE:   return QD_WHITE;
        case SHC_BG_BLACK:                     return QD_BLACK;
        default:                               return dflt;
    }
}

/* THE INVARIANT: ink and paper are never the same colour.
 *
 * Without it text becomes invisible rather than merely ugly, and it is
 * easy to reach by accident -- "\033[30m\033[40m" is black on black,
 * and a plain "\033[40m" is black paper under whatever the default ink
 * happens to be, which on a normal view is also black. A prompt typed
 * by hand can do it, and so can a stray escape in a file being cat'd.
 *
 * The PAPER gives way, not the ink: the text is the thing the user
 * wants to read, so a background that would hide it is replaced with
 * one that cannot. */
static void TVSetColors(short ink, short paper) {
    if (ink == paper) paper = (ink == QD_WHITE) ? QD_BLACK : QD_WHITE;
    ForeColor(ink);
    BackColor(paper);
}

/* The colours a reset returns to, following the view's polarity. */
static short TVDefaultInk(void)   { return gTVInverse ? QD_WHITE : QD_BLACK; }
static short TVDefaultPaper(void) { return gTVInverse ? QD_BLACK : QD_WHITE; }

static void TVApplySGR2(int fg, int bg) {
    TextFace(fg == SHC_BOLD ? bold : 0);
    TVSetColors(SGRToQD(fg, TVDefaultInk()), SGRToQD(bg, TVDefaultPaper()));
}

/* ---- small drawing helpers ---- */

static short PStrWidth(const char *cstr, int len) {
    unsigned char pstr[256];
    TVApplyFont();
    if (len > 255) len = 255;
    if (len < 0) len = 0;
    /* Measure what will be SEEN: escape bytes occupy no pixels, so
     * measuring them wraps styled lines many characters early. */
    {
        char tmp[256];
        int n = len < 255 ? len : 255;
        memcpy(tmp, cstr, (size_t)n);
        tmp[n] = '\0';
        n = shc_strip(tmp);
        pstr[0] = (unsigned char)n;
        memcpy(&pstr[1], tmp, (size_t)n);
    }
    return StringWidth(pstr);
}

static void DrawCStr(short x, short y, const char *s) {
    unsigned char pstr[256];
    const char *p = s, *run;
    int sgr = SHC_RESET, bg = SHC_RESET, len;

    TVApplyFont();
    /* Draw over the erased background rather than painting a white box
     * behind each run, which would undo the inversion. */
    TextMode(srcOr);
    if (gTVInverse) BackColor(QD_BLACK);
    MoveTo(x, y);
    /* One DrawString per attribute run. A line with no escapes yields
     * exactly one run, so unstyled output costs nothing extra. */
    while ((run = shc_next_run2(&p, &sgr, &bg, &len)) != NULL) {
        if (len > 255) len = 255;
        TVApplySGR2(sgr, bg);
        pstr[0] = (unsigned char)len;
        memcpy(&pstr[1], run, (size_t)len);
        DrawString(pstr);
    }
    /* Put the port back the way it was found.
     *
     * BOTH colours, unconditionally. The background used to be restored
     * only when the view was inverted -- so a run carrying "\033[40m"
     * left the port painted black, and the next EraseRect filled with
     * it: a black bar across the window with invisible text under it.
     * (And in the inverted case the old line set white paper under
     * white ink, which was the same fault the other way round.) */
    TextFace(0);
    TVSetColors(TVDefaultInk(), TVDefaultPaper());
}

static int GetLineHeight(void) {
    FontInfo fi;
    TVApplyFont();
    GetFontInfo(&fi);
    int h = fi.ascent + fi.descent + fi.leading;
    return h > 0 ? h : 12;
}

static int GetVisibleLineCount(void) {
    int lineH = GetLineHeight();
    int h = (gTVRect.bottom - gTVRect.top) / lineH;
    return h > 0 ? h : 1;
}

/* Draws one visible row (0 .. visible-1), erasing only that row's own
 * rect first. Drawing per-row rather than clearing the whole view is
 * what keeps appends from flickering. */
static void DrawVisibleRow(int row) {
    FontInfo fi;
    GetFontInfo(&fi);
    int lineH = GetLineHeight();
    int idx = gScrollTop + row;

    Rect rowRect;
    rowRect.left   = gTVRect.left;
    rowRect.right  = gTVRect.right;
    rowRect.top    = (short)(gTVRect.top + row * lineH);
    rowRect.bottom = (short)(rowRect.top + lineH);
    if (rowRect.bottom > gTVRect.bottom) rowRect.bottom = gTVRect.bottom;
    if (rowRect.top >= gTVRect.bottom) return;

    TVErase(&rowRect);
    if (idx >= 0 && idx < gLineCount)
        DrawCStr((short)(gTVRect.left + 2), (short)(rowRect.top + fi.ascent), gLines[idx]);
}

/* ---- line buffer management ---- */

static void AddLine(const char *line) {
    if (gLineCount >= TV_MAX_LINES) {
        /* Ring-buffer trim: drop the oldest batch. Plain memmove over
         * our own array -- no hidden 16-bit internal state to
         * corrupt, unlike TextEdit's equivalent. */
        memmove(gLines, gLines[TV_TRIM_BATCH],
                (size_t)(TV_MAX_LINES - TV_TRIM_BATCH) * TV_MAX_LINE_LEN);
        gLineCount -= TV_TRIM_BATCH;
        gScrollTop -= TV_TRIM_BATCH;
        if (gScrollTop < 0) gScrollTop = 0;
    }
    strncpy(gLines[gLineCount], line, TV_MAX_LINE_LEN - 1);
    gLines[gLineCount][TV_MAX_LINE_LEN - 1] = '\0';
    gLineCount++;
}

/* Greedy word-wrap of a single break-free segment, using real
 * StringWidth measurements against the transcript's current width
 * rather than a guessed characters-per-line ratio. */
static void WrapAndAddSegment(const char *seg) {
    int maxWidth = (gTVRect.right - gTVRect.left) - 4;
    if (maxWidth < 20) maxWidth = 20;

    if (seg[0] == '\0') { AddLine(""); return; }

    char line[TV_MAX_LINE_LEN];
    int linelen = 0;
    line[0] = '\0';
    const char *p = seg;

    while (*p) {
        const char *wordStart = p;
        while (*p && *p != ' ') p++;
        while (*p == ' ') p++;
        int wordLen = (int)(p - wordStart);
        if (wordLen >= TV_MAX_LINE_LEN - 1) wordLen = TV_MAX_LINE_LEN - 2;

        if (linelen == 0) {
            memcpy(line, wordStart, (size_t)wordLen);
            linelen = wordLen;
            line[linelen] = '\0';
            continue;
        }

        char trial[TV_MAX_LINE_LEN];
        int triallen = linelen + wordLen;
        if (triallen >= TV_MAX_LINE_LEN) triallen = TV_MAX_LINE_LEN - 1;
        memcpy(trial, line, (size_t)linelen);
        memcpy(trial + linelen, wordStart, (size_t)(triallen - linelen));
        trial[triallen] = '\0';

        if (PStrWidth(trial, triallen) <= maxWidth) {
            memcpy(line, trial, (size_t)triallen + 1);
            linelen = triallen;
        } else {
            AddLine(line);
            memcpy(line, wordStart, (size_t)wordLen);
            linelen = wordLen;
            line[linelen] = '\0';
        }
    }
    AddLine(line);
}

static void ScrollToBottom(void) {
    int visible = GetVisibleLineCount();
    gScrollTop = gLineCount - visible;
    if (gScrollTop < 0) gScrollTop = 0;
}

static void UpdateScrollbarRange(void) {
    if (!gTVScrollBar) return;
    int visible = GetVisibleLineCount();
    int maxScroll = gLineCount - visible;
    if (maxScroll < 0) maxScroll = 0;
    SetControlMaximum(gTVScrollBar, (short)maxScroll);
    SetControlValue(gTVScrollBar, (short)gScrollTop);
}

/* ---- public API ---- */

void TV_Redraw(void) {
    dlog_write_chk(debugOn, "TV_Redraw %s", MAC_ARCH_STR);
    if (!gTVWindow) return;
    SetPort(gTVWindow);

    RgnHandle savedClip = NewRgn();
    GetClip(savedClip);
    ClipRect(&gTVRect);
    TVErase(&gTVRect);

    int visible = GetVisibleLineCount();
    int i;
    for (i = 0; i < visible; i++) {
        if (gScrollTop + i >= gLineCount) break;
        DrawVisibleRow(i);
    }

    SetClip(savedClip);
    DisposeRgn(savedClip);

    if (gTVScrollBar)
        Draw1Control(gTVScrollBar);
}

void TV_Init(WindowPtr window, Rect transcriptRect, ControlHandle scrollBar) {
    /* Adopt the font the frontend has already chosen for this port,
     * so the widget matches the rest of the window and needs no font
     * constant of its own. */
    if (window) {
        gTVFontNum  = ((GrafPtr)window)->txFont;
        gTVFontSize = ((GrafPtr)window)->txSize;
    }

    dlog_write_chk(debugOn, "TV_Init %s", MAC_ARCH_STR);
    gTVWindow = window;
    gTVRect = transcriptRect;
    gTVScrollBar = scrollBar;
    UpdateScrollbarRange();
}

void TV_Resize(Rect newTranscriptRect) {
    dlog_write_chk(debugOn, "TV_Resize %s", MAC_ARCH_STR);
    gTVRect = newTranscriptRect;
    ScrollToBottom();
    UpdateScrollbarRange();
}

void TV_AppendText(const char *text) {
    dlog_write_chk(debugOn, "TV_AppendText %s", MAC_ARCH_STR);
    char buf[sizeof(gOpenText) + 1024];
    size_t open = strlen(gOpenText);
    memcpy(buf, gOpenText, open);
    strncpy(buf + open, text, sizeof(buf) - open - 1);
    buf[sizeof(buf) - 1] = '\0';

    int oldScrollTop = gScrollTop;
    int visible = GetVisibleLineCount();

    /* Take back the open line's rows; it is wrapped again below. */
    if (gOpenRows > gLineCount) gOpenRows = gLineCount;
    gLineCount -= gOpenRows;
    int reopened = gOpenRows;
    gOpenRows = 0;
    int oldBottomRow = gLineCount - gScrollTop;  /* first row to repaint */
    if (oldBottomRow < 0) oldBottomRow = 0;

    /* Split on BOTH '\n' and '\r'. Callers may hand us either: the
     * native frontends historically converted '\n' to '\r' for
     * TextEdit's benefit. Only a line break ends a line; the text
     * after the last one becomes the open line. */
    char *lineStart = buf;
    char *p = buf;
    for (;; p++) {
        if (*p == '\n' || *p == '\r') {
            *p = '\0';
            WrapAndAddSegment(lineStart);
            lineStart = p + 1;
        } else if (*p == '\0') {
            break;
        }
    }
    if (*lineStart) {
        int before = gLineCount;
        WrapAndAddSegment(lineStart);
        gOpenRows = gLineCount - before;
        strncpy(gOpenText, lineStart, sizeof(gOpenText) - 1);
        gOpenText[sizeof(gOpenText) - 1] = '\0';
    } else {
        gOpenText[0] = '\0';
    }

    ScrollToBottom();
    UpdateScrollbarRange();

    if (!gTVWindow) return;
    SetPort(gTVWindow);

    RgnHandle savedClip = NewRgn();
    GetClip(savedClip);
    ClipRect(&gTVRect);

    /* Incremental drawing. Erasing and redrawing the entire transcript
     * on every append is what made generated text flicker; instead
     * only touch the rows that actually changed. */
    int delta = gScrollTop - oldScrollTop;
    if (delta == 0) {
        /* View didn't move: just paint the newly-added rows. */
        int row;
        for (row = oldBottomRow; row < visible; row++) {
            if (gScrollTop + row >= gLineCount) break;
            DrawVisibleRow(row);
        }
    } else if (delta > 0 && delta < visible) {
        /* View scrolled up by `delta` lines: shift the existing
         * pixels and repaint only the newly-exposed bottom rows. */
        int lineH = GetLineHeight();
        RgnHandle updRgn = NewRgn();
        ScrollRect(&gTVRect, 0, (short)(-delta * lineH), updRgn);
        DisposeRgn(updRgn);
        int row = visible - delta;
        /* Rows of a reopened line moved up with the rest: paint them too. */
        if (reopened && oldBottomRow - delta < row) row = oldBottomRow - delta;
        if (row < 0) row = 0;
        for (; row < visible; row++) {
            if (gScrollTop + row >= gLineCount) break;
            DrawVisibleRow(row);
        }
    } else {
        /* Jumped further than one screenful -- full repaint is
         * cheapest and correct. */
        TVErase(&gTVRect);
        int row;
        for (row = 0; row < visible; row++) {
            if (gScrollTop + row >= gLineCount) break;
            DrawVisibleRow(row);
        }
    }

    SetClip(savedClip);
    DisposeRgn(savedClip);

    if (gTVScrollBar)
        Draw1Control(gTVScrollBar);
}

void TV_HandleScrollbarClick(Point local) {
    dlog_write_chk(debugOn, "TV_HandleScrollbarClick %s", MAC_ARCH_STR);
    if (!gTVScrollBar) return;
    short part = TestControl(gTVScrollBar, local);
    if (part == 0) return;

    int visible = GetVisibleLineCount();
    int maxScroll = gLineCount - visible;
    if (maxScroll < 0) maxScroll = 0;

    if (part == inThumb) {
        TrackControl(gTVScrollBar, local, NULL);
        gScrollTop = GetControlValue(gTVScrollBar);
    } else {
        int step = (part == inPageUp || part == inPageDown)
            ? (visible > 1 ? visible - 1 : 1) : 1;
        TrackControl(gTVScrollBar, local, NULL);
        if (part == inUpButton || part == inPageUp)
            gScrollTop -= step;
        else if (part == inDownButton || part == inPageDown)
            gScrollTop += step;
    }

    if (gScrollTop < 0) gScrollTop = 0;
    if (gScrollTop > maxScroll) gScrollTop = maxScroll;
    SetControlValue(gTVScrollBar, (short)gScrollTop);
    TV_Redraw();
}

void TV_Clear(void) {
    dlog_write_chk(debugOn, "TV_Clear %s", MAC_ARCH_STR);
    gLineCount = 0;
    gScrollTop = 0;
    gOpenRows = 0;
    gOpenText[0] = '\0';
    UpdateScrollbarRange();
}

#endif /* MAC_PORT */
