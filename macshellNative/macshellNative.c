/*
 * macshellNative.c -- macshell in a real Macintosh window.
 *
 * WHY THIS EXISTS
 * RetroConsole does not work on a 68k Mac under Mini vMac with System
 * 7.5.5 -- the console build bombs at launch -- while the native
 * QuickDraw frontend the games use runs fine on the same setup. It
 * works on newer PowerPC machines, which is why the console build was
 * fine on Mac OS 9 and not on the 68k.
 *
 * So this is the frontend to use on 68k. It reuses libnativeui's
 * transcript widget, exactly as adventureNative does: a scrolling
 * line buffer with a scrollbar, and a TextEdit record for one line of
 * input. No RetroConsole, no stdio.
 */

/* The same compatibility block the game frontends carry. Retro68's
 * Universal Interfaces do not provide these as linkable functions:
 * HiWord/LoWord are trivial arithmetic, and OpenDeskAcc is meaningless
 * without desk accessories. Defining them here rather than calling
 * them was what the games already did; macshellNative was written
 * without it and failed at link on both architectures. */
#ifndef HiWord
#define HiWord(x) ((short)(((unsigned long)(x)>>16)&0xFFFF))
#endif
#ifndef LoWord
#define LoWord(x) ((short)((unsigned long)(x)&0xFFFF))
#endif
#ifndef OpenDeskAcc
#define OpenDeskAcc(x) ((void)0)
#endif

#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Menus.h>
#include <Events.h>
#include <Fonts.h>
#include <TextEdit.h>
#include <Controls.h>
#include <Dialogs.h>
#include <OSUtils.h>
#include <Memory.h>

#include "shcolor.h"
#include "shrc.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#include "mac_compat.h"
#include "transcript_view.h"
#include "shell.h"
#include "debuglog.h"
#include "boottrace.h"
#include "macae.h"

/* The Control Manager constants are not all exposed by the Universal
 * Interfaces in this configuration; same fallbacks the games use. */
#ifndef inUpButton
#define inUpButton   20
#define inDownButton 21
#define inPageUp     22
#define inPageDown   23
#endif
#ifndef inThumb
#define inThumb 129
#endif
/* inGrow is the size box. No game frontend handles it, so there is no
 * evidence in this project that Retro68's headers define it -- guarded
 * like the Control Manager constants above rather than assumed. */
#ifndef inGrow
#define inGrow 5
#endif
#ifndef scrollBarProc
#define scrollBarProc 16
#endif

#define SCROLLBAR_W 16
#define MARGIN       4
#define INPUT_H     20
#define MENUBAR_H   20
#define TITLEBAR_H  20
#define OUTER_MARGIN 4

/* Window sizes. A fixed window does not scale: 490x276 leaves dead
 * space on a 640x480 screen and does not fit a 512x342 Macintosh Plus
 * screen at all once the menu bar and title bar are taken off. The
 * profiles are chosen against the classic screen sizes rather than
 * round numbers. */
typedef struct { const char *name; short w, h; } WinProfile;
static const WinProfile kProfiles[] = {
    { "Small (512 x 342 screen)",  480, 270 },
    { "Medium (640 x 480 screen)", 600, 400 },
    { "Large (800 x 600 screen)",  760, 520 },
    { "Huge (1024 x 768 screen)",  960, 660 }
};
#define NUM_PROFILES ((int)(sizeof(kProfiles)/sizeof(kProfiles[0])))
#define WIN_FIT_ITEM (NUM_PROFILES + 2)   /* after the separator */

static short gWinW, gWinH;
static int   gProfile = -1;   /* -1 once the window is a custom size */

static WindowPtr   gWindow;
static TEHandle    gInputTE;
static ControlHandle gScroll;
static Rect        gTranscriptRect, gScrollRect, gInputRect, gInputTextRect;
static MenuHandle  gAppleMenu, gFileMenu, gFontMenu, gViewMenu, gWinMenu;

/* The sizes offered. Fixed list rather than every size, because only
 * these have bitmap faces for the fonts a Classic Mac ships with;
 * anything else is scaled and looks poor. */
/* Defined below, beside the rest of the $FONT/$FONTSIZE handling;
 * declared here because SetupMenus registers the watcher. */
static void OnVarChanged(const char *name, const char *value);
static void SetVarFromMenu(const char *name, const char *value);
static void SetVarQuiet(const char *name, const char *value);
static void SeedAppearanceVars(void);
static void SetSizeVar(short size);

static const short kSizes[] = { 9, 10, 12, 14, 18 };
#define N_SIZES ((int)(sizeof(kSizes)/sizeof(kSizes[0])))
#define VIEW_INVERSE_ITEM (N_SIZES + 2)
/* A separator, then the three prompt presets. */
#define VIEW_PS1_PLAIN    (N_SIZES + 4)
static int         gQuit;
static int         gHistPos;

/* ------------------------------------------------------------------ */
/* Output: the shell writes through these                              */
/* ------------------------------------------------------------------ */

/* Partial-line buffer.
 *
 * ls writes one padded column at a time. TV_AppendText() keeps an open
 * line, so that alone would be correct, but each call redraws; text is
 * gathered here and handed over when a newline arrives, which keeps
 * long listings fast. */
static char gPending[1024];
static int  gPendingLen;

static void FlushPending(int withNewline) {
    if (gPendingLen == 0 && !withNewline) return;
    gPending[gPendingLen] = '\0';
    TV_AppendText(gPending);
    if (withNewline) TV_AppendText("\n");
    gPendingLen = 0;
}

void sh_out(const char *s) {
    /* A whole line: append any partial text first so ordering holds. */
    if (gPendingLen) {
        int n = (int)strlen(s);
        if (gPendingLen + n < (int)sizeof(gPending) - 1) {
            memcpy(gPending + gPendingLen, s, (size_t)n);
            gPendingLen += n;
            FlushPending(1);
            return;
        }
        FlushPending(0);
    }
    TV_AppendText(s);
    TV_AppendText("\n");
}

void sh_outf(const char *fmt, ...) {
    char buf[1024];
    const char *p;
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);

    for (p = buf; *p; p++) {
        if (*p == '\n' || *p == '\r') { FlushPending(1); continue; }
        if (gPendingLen < (int)sizeof(gPending) - 1)
            gPending[gPendingLen++] = *p;
        else
            FlushPending(1);          /* absurdly long line: break it */
    }
}

/* ------------------------------------------------------------------ */
/* Input line                                                          */
/* ------------------------------------------------------------------ */

/* Defined below with the rest of the colour handling; declared here
 * because SetInputText needs the port in known colours before
 * TextEdit draws into it. */
static void ApplyInputColors(void);

static void SetInputText(const char *s) {
    TESetText((Ptr)s, (long)strlen(s), gInputTE);
    TESetSelect(32767, 32767, gInputTE);
    /* The port may have been left painted by a coloured prompt, and
     * TextEdit draws in whatever colours it finds. Recalling history
     * would then paint the line in the prompt's colours -- which, if
     * those were black on black, means an input box you cannot read.
     * The full-redraw paths already did this; the ones that only touch
     * the text did not. */
    ApplyInputColors();
    TEUpdate(&gInputTextRect, gInputTE);
}

static void ClearInput(void) {
    SetInputText("");
}

static void GetInputText(char *out, int cap) {
    CharsHandle h = TEGetText(gInputTE);
    long n = (**gInputTE).teLength;
    if (n > cap - 1) n = cap - 1;
    HLock((Handle)h);
    memcpy(out, *h, (size_t)n);
    HUnlock((Handle)h);
    out[n] = '\0';
}

/* Sets the port's colours for the input area. TextEdit draws with the
 * port's fore and back colours, so inverting the transcript without
 * doing this left the input box, its frame and its text black-on-white
 * inside an otherwise inverted window -- only the caret looked right. */
/* The prompt strip's own SGR mapping. Separate from the transcript's
 * because the default here follows the INPUT area's polarity, which is
 * what ApplyInputColors sets -- a reset in the prompt must return to
 * the input colours, not the transcript's. */
/* Ink and paper are never the same -- the same invariant the
 * transcript keeps, and for the same reason: black on black is not
 * ugly, it is invisible, and "\033[40m" alone reaches it. The paper
 * gives way, since the text is what the user wants to read. */
static void SetSafeColors(short ink, short paper) {
    if (ink == paper) paper = (ink == 30 /*white*/) ? 33 : 30;
    ForeColor(ink);
    BackColor(paper);
}

static short PromptSGRToQD(int sgr, short dflt) {
    switch (sgr) {
        case SHC_RED:     case SHC_BG_RED:     return 205;
        case SHC_GREEN:   case SHC_BG_GREEN:   return 341;
        case SHC_YELLOW:  case SHC_BG_YELLOW:  return 69;
        case SHC_BLUE:    case SHC_BG_BLUE:    return 409;
        case SHC_MAGENTA: case SHC_BG_MAGENTA: return 137;
        case SHC_CYAN:    case SHC_BG_CYAN:    return 273;
        case SHC_WHITE:   case SHC_BG_WHITE:   return 30;
        case SHC_BG_BLACK:                     return 33;
        default:                               return dflt;
    }
}

/* The prompt strip's own mapping. Its defaults follow the INPUT area's
 * polarity, not the transcript's -- a reset in the prompt must return
 * to the input colours, which is what ApplyInputColors sets. */
static void TVApplyPromptColors(int fg, int bg) {
    short dfore = TV_GetInverse() ? 30 : 33;
    short dback = TV_GetInverse() ? 33 : 30;
    TextFace(fg == SHC_BOLD ? bold : 0);
    SetSafeColors(PromptSGRToQD(fg, dfore), PromptSGRToQD(bg, dback));
}

/* The input area's normal colours. Everything that draws there calls
 * this first, and DrawPrompt calls it again afterwards, so a coloured
 * prompt cannot leave the port painted for the next thing to use --
 * which is how an EraseRect came to fill a bar with black. */
static void ApplyInputColors(void) {
    TextFace(0);
    if (TV_GetInverse()) SetSafeColors(30, 33);   /* white on black */
    else                 SetSafeColors(33, 30);   /* black on white */
}

/* Paints the input area's background, then its frame, in the current
 * scheme. EraseRect uses the BACK colour, which ApplyInputColors has
 * just set. */
static void DrawInputFrame(void) {
    ApplyInputColors();
    EraseRect(&gInputRect);
    FrameRect(&gInputRect);
}

/* Draws the prompt above the input box, so the working directory is
 * visible without spending a line of transcript on it. */
static void DrawPrompt(void) {
    Str255 p;
    Rect strip;
    ApplyInputColors();
    /* Erase the strip first. The prompt is drawn straight over
     * whatever was there, so a shorter path left the tail of the
     * previous one behind and the two overlapped character by
     * character -- which is why "Mini" came out as "M$ni" and
     * "Applications" as "@pplications". */
    strip = gInputRect;
    strip.bottom = gInputRect.top - 1;
    strip.top = strip.bottom - 14;
    if (strip.top < gTranscriptRect.bottom) strip.top = gTranscriptRect.bottom;
    EraseRect(&strip);

    /* WALKED AS COLOURED RUNS, not handed straight to DrawString.
     *
     * $PS1 may contain ANSI escapes now, and drawing them raw put the
     * bytes of "\033[32m" on screen as literal glyphs -- a row of junk
     * in this strip, immovable because the strip is redrawn in place
     * rather than scrolled. The transcript already parsed ANSI; this,
     * the other place a prompt is drawn, did not.
     *
     * Only the FIRST line is drawn. A prompt with \n in it (the
     * "twoline" style) has nowhere to put the second line here, and a
     * newline drawn as a character is more junk. */
    {
        const char *p8 = sh_prompt();
        const char *run;
        int fg = SHC_RESET, bg = SHC_RESET, len;
        short x = gInputRect.left;

        MoveTo(x, gInputRect.top - 3);
        while ((run = shc_next_run2(&p8, &fg, &bg, &len)) != NULL) {
            int i, keep = len;
            for (i = 0; i < len; i++)
                if (run[i] == '\n' || run[i] == '\r') { keep = i; break; }
            if (keep > 255) keep = 255;
            if (keep > 0) {
                TVApplyPromptColors(fg, bg);
                p[0] = (unsigned char)keep;
                memcpy(p + 1, run, (size_t)keep);
                DrawString(p);
            }
            if (keep != len) break;             /* stop at the newline */
        }
        ApplyInputColors();                     /* leave the pen as found */
    }
}

/* ------------------------------------------------------------------ */
/* Mid-script `read`: a nested event loop                              */
/* ------------------------------------------------------------------ */

static int NativeReadLine(char *out, int cap);

/* ------------------------------------------------------------------ */
/* Layout                                                              */
/* ------------------------------------------------------------------ */

static void LayoutWindow(void) {
    Rect r = gWindow->portRect;

    gInputRect = r;
    gInputRect.top = r.bottom - INPUT_H - MARGIN;
    gInputRect.bottom = r.bottom - MARGIN;
    InsetRect(&gInputRect, MARGIN, 0);

    gInputTextRect = gInputRect;
    InsetRect(&gInputTextRect, 4, 3);

    gTranscriptRect = r;
    gTranscriptRect.bottom = gInputRect.top - MARGIN - 12;   /* prompt line */
    gTranscriptRect.right -= SCROLLBAR_W;
    InsetRect(&gTranscriptRect, MARGIN, MARGIN);

    gScrollRect = r;
    gScrollRect.left = r.right - SCROLLBAR_W;
    gScrollRect.bottom = gTranscriptRect.bottom + MARGIN;
    gScrollRect.top = MARGIN;
}

/* How much room the screen actually offers, once the menu bar, title
 * bar and a margin are taken off. Every size is clamped to this, so a
 * profile larger than the screen simply becomes "as large as fits"
 * rather than a window with its controls off the edge. */
static void ScreenLimits(short *maxW, short *maxH) {
    Rect scr = qd.screenBits.bounds;
    *maxW = (short)((scr.right - scr.left) - 2 * OUTER_MARGIN);
    *maxH = (short)((scr.bottom - scr.top) - MENUBAR_H - TITLEBAR_H
                    - 2 * OUTER_MARGIN);
    if (*maxW < 240) *maxW = 240;         /* never smaller than usable */
    if (*maxH < 160) *maxH = 160;
}

/* Applies a window size, preserving whatever is typed in the input
 * box. The TextEdit record has to be rebuilt because its view and
 * destination rectangles are fixed at creation. */
static void ApplyWindowSize(short w, short h) {
    char pending[SH_MAX_LINE + 1];
    short maxW, maxH;

    ScreenLimits(&maxW, &maxH);
    if (w > maxW) w = maxW;
    if (h > maxH) h = maxH;
    gWinW = w; gWinH = h;

    pending[0] = '\0';
    if (gInputTE) GetInputText(pending, sizeof(pending));

    MoveWindow(gWindow, OUTER_MARGIN, MENUBAR_H + TITLEBAR_H, false);
    SizeWindow(gWindow, w, h, true);
    SetPort(gWindow);
    LayoutWindow();

    if (gInputTE) { TEDispose(gInputTE); gInputTE = NULL; }
    gInputTE = TENew(&gInputTextRect, &gInputTextRect);
    TEActivate(gInputTE);
    if (pending[0]) SetInputText(pending);

    if (gScroll) {
        MoveControl(gScroll, gScrollRect.left, gScrollRect.top);
        SizeControl(gScroll,
                    (short)(gScrollRect.right - gScrollRect.left),
                    (short)(gScrollRect.bottom - gScrollRect.top));
    }
    TV_Resize(gTranscriptRect);

    ApplyInputColors();
    EraseRect(&gWindow->portRect);
    TV_Redraw();
    DrawInputFrame();
    DrawPrompt();
    ApplyInputColors();
    TEUpdate(&gInputTextRect, gInputTE);
    ForeColor(33); BackColor(30);
    DrawControls(gWindow);
}

/* Picks the largest profile that fits this screen, so the default is
 * sensible on a Plus and on a 21-inch monitor alike. */
static int PickAutoProfile(void) {
    short maxW, maxH;
    int i;
    ScreenLimits(&maxW, &maxH);
    for (i = NUM_PROFILES - 1; i >= 0; i--)
        if (kProfiles[i].w <= maxW && kProfiles[i].h <= maxH)
            return i;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Menus                                                               */
/* ------------------------------------------------------------------ */

/* Ticks the item matching the current size, and the inverse item. */
static void SyncViewMenu(void) {
    int i;
    if (!gViewMenu) return;
    for (i = 0; i < N_SIZES; i++)
        CheckItem(gViewMenu, (short)(i + 1),
                  TV_GetFontSize() == kSizes[i]);
    CheckItem(gViewMenu, VIEW_INVERSE_ITEM, TV_GetInverse() ? true : false);

    /* Window menu: tick the active profile, and grey out any profile
     * too large for this screen rather than letting it be chosen and
     * silently clamped. */
    if (gWinMenu) {
        short maxW, maxH;
        ScreenLimits(&maxW, &maxH);
        for (i = 0; i < NUM_PROFILES; i++) {
            CheckItem(gWinMenu, (short)(i + 1), gProfile == i);
            if (kProfiles[i].w <= maxW && kProfiles[i].h <= maxH)
                EnableItem(gWinMenu, (short)(i + 1));
            else
                DisableItem(gWinMenu, (short)(i + 1));
        }
    }
}

static void SetupMenus(void) {
    Handle mbar = GetNewMBar(128);
    if (mbar) {
        SetMenuBar(mbar);
        gAppleMenu = GetMenuHandle(128);
        gFileMenu  = GetMenuHandle(129);
        gFontMenu  = GetMenuHandle(130);
        gViewMenu  = GetMenuHandle(131);
        gWinMenu   = GetMenuHandle(132);
        if (gAppleMenu) AppendResMenu(gAppleMenu, 'DRVR');
        /* The Font menu is filled from the installed fonts at run time;
         * hard-coding a list would be wrong on any machine but mine. */
        if (gFontMenu) AppendResMenu(gFontMenu, 'FONT');
        SyncViewMenu();
        DrawMenuBar();
        /* The window is the source of truth at startup, so the
         * variables are seeded from it rather than the other way
         * round -- there is no saved setting yet, and inventing one
         * would fight whatever the frontend chose. */
        var_watch(OnVarChanged);
    }
}

/* A font or size change alters the metrics, so the whole window is
 * redrawn. Lines already wrapped keep their breaks -- see the note in
 * transcript_view.h. */
static void AppearanceChanged(void) {
    SyncViewMenu();
    SetPort(gWindow);
    InvalRect(&gWindow->portRect);
}


/* ---- settings that live in environment variables -------------------
 *
 * $FONT and $FONTSIZE are the SINGLE place these settings live. The
 * menus do not hold a second copy: choosing from a menu sets the
 * variable, and the variable is what changes the window. That way
 * `export FONTSIZE=12` and the View menu cannot disagree, and either
 * can be scripted from macshellrc.
 *
 * gApplying guards the loop: applying a variable ticks the menu, and
 * a menu choice sets the variable, so without it the two would call
 * each other. */
static int gApplying;

static void ApplyFontVar(const char *value) {
    Str255 pname;
    short num = 0;
    int n = 0;
    while (value[n] && n < 254) { pname[n + 1] = (unsigned char)value[n]; n++; }
    pname[0] = (unsigned char)n;
    if (n == 0) return;
    GetFNum(pname, &num);
    /* GetFNum answers 0 for a name it does not know, and 0 is the
     * system font -- a silent wrong answer. Chicago is the one font
     * genuinely numbered 0, so accept that by name and nothing else. */
    if (num != 0 || (pname[1] == 'C' && n >= 7)) {
        TV_SetFont(num, -1);
        AppearanceChanged();
    }
}

/* $WINDOW -- the window's size, as "WIDTHxHEIGHT".
 *
 * Readable and settable, so `echo $WINDOW` answers and macshellrc can
 * ask for a size at startup. ApplyWindowSize already clamps to what
 * the screen can hold, so a request too large for the machine is
 * honoured as far as it can be rather than refused -- which matters
 * when one rc file is carried between a Plus and a colour machine.
 *
 * The variable is then rewritten with what was ACTUALLY applied. A
 * setting that reports what you asked for rather than what you got is
 * worse than useless when the two differ, and here they often will. */
static void SetWindowVarActual(void) {
    char buf[16];
    sprintf(buf, "%dx%d", (int)gWinW, (int)gWinH);
    /* var_set directly rather than through SetVarQuiet: this runs from
     * inside the watcher, where gApplying is set and the quiet setter
     * would decline. The watcher itself still declines, so nothing
     * recurses. */
    var_set("WINDOW", buf);
    var_export("WINDOW");
}

static void ApplyWindowVar(const char *value) {
    int w = 0, h = 0, i = 0;
    short maxW, maxH;

    while (value[i] >= '0' && value[i] <= '9') w = w * 10 + (value[i++] - '0');
    if (value[i] != 'x' && value[i] != 'X') return;
    i++;
    while (value[i] >= '0' && value[i] <= '9') h = h * 10 + (value[i++] - '0');
    if (value[i] != '\0') return;                 /* trailing rubbish */

    /* A floor as well as the ceiling ApplyWindowSize applies. A window
     * of 20x10 is not a preference, it is a typo, and it would leave
     * nothing to type into and no menu bar route back. */
    if (w < 200 || h < 120) return;

    ScreenLimits(&maxW, &maxH);
    if (w > maxW) w = maxW;
    if (h > maxH) h = maxH;
    if (w == gWinW && h == gWinH) return;

    gProfile = -1;                              /* no longer a preset */
    ApplyWindowSize((short)w, (short)h);
    SetWindowVarActual();
    SyncViewMenu();
}

/* $SCREEN -- the WINDOW's black/white polarity.
 *
 * Its own variable, separate from $PS1, because the two are different
 * settings that were being confused for one. $PS1 colours the PROMPT;
 * $SCREEN decides what the whole window is drawn on, and every default
 * ink and paper in the frontend follows from it. Tangling them meant a
 * prompt preset appeared to change the theme, and changing the theme
 * appeared to break the prompt.
 *
 * Values are spelled the way they read: "white-on-black" or
 * "black-on-white". Anything else is ignored rather than guessed at. */
static void ApplyScreenVar(const char *value) {
    int want;
    if      (!strcmp(value, "white-on-black")) want = 1;
    else if (!strcmp(value, "black-on-white")) want = 0;
    else return;
    if (want == (TV_GetInverse() ? 1 : 0)) return;

    TV_SetInverse(want);
    /* Repaint the whole window: the input box, its frame and its text
     * all change scheme, not only the transcript. */
    SetPort(gWindow);
    ApplyInputColors();
    EraseRect(&gWindow->portRect);
    InvalRect(&gWindow->portRect);
    AppearanceChanged();
    SyncViewMenu();
}

static void ApplySizeVar(const char *value) {
    int size = 0, i = 0;
    while (value[i] >= '0' && value[i] <= '9') size = size * 10 + (value[i++] - '0');
    /* A refusal beats an unreadable window: a size of 0 or 400 is not
     * a preference, it is a typo. */
    if (size < 6 || size > 36) return;
    TV_SetFont(-1, (short)size);
    AppearanceChanged();
}

static void OnVarChanged(const char *name, const char *value) {
    if (gApplying) return;
    gApplying = 1;
    if      (!strcmp(name, "FONT"))     ApplyFontVar(value);
    else if (!strcmp(name, "FONTSIZE")) ApplySizeVar(value);
    else if (!strcmp(name, "SCREEN"))   ApplyScreenVar(value);
    else if (!strcmp(name, "WINDOW"))   ApplyWindowVar(value);
    gApplying = 0;
}

/* Records what the window is actually showing, so the variable stays
 * true after a menu choice. */
/* Sets the variable and nothing else. */
static void SetVarQuiet(const char *name, const char *value) {
    if (gApplying) return;
    gApplying = 1;
    var_set(name, value);
    var_export(name);
    gApplying = 0;
}

/* Sets it AND records it in macshellrc, so a setting chosen from a
 * menu is still there next time -- a preference that has to be re-made
 * every launch is not a preference. `prompt` already behaves this way.
 *
 * ONLY for deliberate choices. Seeding at startup must NOT come
 * through here: it would rewrite the startup file on every launch with
 * whatever the window happened to show, quietly overwriting values the
 * user had put there by hand. */
static void SetVarFromMenu(const char *name, const char *value) {
    if (gApplying) return;
    SetVarQuiet(name, value);
    shrc_set_export(name, value);
}

/* Writes what the window is ACTUALLY showing into the variables, so
 * `echo $FONT` and `echo $FONTSIZE` answer before anything has been
 * chosen from a menu. The window is the source of truth here: there is
 * no saved setting yet, and inventing one would fight the frontend. */
static void SeedAppearanceVars(void) {
    Str255 fname;
    char cname[64];
    int ln, k;

    /* GetFontName answers "Chicago" for family 0, which is the truth
     * rather than a placeholder -- 0 really is the system font. */
    GetFontName(TV_GetFontNum(), fname);
    ln = fname[0] < 63 ? fname[0] : 63;
    for (k = 0; k < ln; k++) cname[k] = (char)fname[k + 1];
    cname[ln] = '\0';
    if (ln > 0) SetVarQuiet("FONT", cname);

    {
        char buf[8];
        sprintf(buf, "%d", (int)TV_GetFontSize());
        SetVarQuiet("FONTSIZE", buf);
    }
    SetVarQuiet("SCREEN", TV_GetInverse() ? "white-on-black"
                                          : "black-on-white");
    {
        char buf[16];
        sprintf(buf, "%dx%d", (int)gWinW, (int)gWinH);
        SetVarQuiet("WINDOW", buf);
    }
}

static void SetSizeVar(short size) {
    char buf[8];
    sprintf(buf, "%d", (int)size);
    SetVarFromMenu("FONTSIZE", buf);
}

static void DoMenu(long sel) {
    short mid = HiWord(sel), mit = LoWord(sel);
    if (mid == 128) {
        if (mit == 1) {
            /* About: use the transcript rather than a dialog, so the
             * app needs no DLOG resources. */
            sh_out("");
            sh_out("macshell -- a POSIX-style shell for Classic Mac OS.");
            sh_out("Type 'help' for commands, or 'man' for the manual.");
        } else {
            Str255 name;
            GetMenuItemText(gAppleMenu, mit, name);
            OpenDeskAcc(name);
        }
    } else if (mid == 129) {
        if (mit == 1) {                       /* New session */
            TV_Clear();
            ClearInput();
            sh_init();
        } else if (mit == 3) {                /* Quit */
            gQuit = 1;
        }
    } else if (mid == 130 && gFontMenu) {     /* Font */
        Str255 name;
        short num = 0;
        GetMenuItemText(gFontMenu, mit, name);
        GetFNum(name, &num);
        /* GetFNum yields 0 for a name it does not know, and 0 is the
         * system font -- a silent wrong answer. Only apply a real one. */
        if (num != 0 || (name[0] && name[1] == 'C')) {
            char cname[64];
            int k, ln = name[0] < 63 ? name[0] : 63;
            TV_SetFont(num, -1);
            AppearanceChanged();
            for (k = 0; k < ln; k++) cname[k] = (char)name[k + 1];
            cname[ln] = '\0';
            SetVarFromMenu("FONT", cname);
        }
    } else if (mid == 132 && gWinMenu) {      /* Window */
        if (mit >= 1 && mit <= NUM_PROFILES) {
            char buf[16];
            gProfile = mit - 1;
            ApplyWindowSize(kProfiles[gProfile].w, kProfiles[gProfile].h);
            SyncViewMenu();
            /* The size that was actually applied, not the one asked
             * for -- the profile may have been clamped to the screen. */
            sprintf(buf, "%dx%d", (int)gWinW, (int)gWinH);
            SetVarFromMenu("WINDOW", buf);
        } else if (mit == WIN_FIT_ITEM) {     /* Fit to Screen */
            char buf[16];
            short maxW, maxH;
            ScreenLimits(&maxW, &maxH);
            gProfile = -1;                    /* no longer a preset */
            ApplyWindowSize(maxW, maxH);
            SyncViewMenu();
            sprintf(buf, "%dx%d", (int)gWinW, (int)gWinH);
            SetVarFromMenu("WINDOW", buf);
        }
    } else if (mid == 131 && gViewMenu) {     /* View */
        if (mit >= 1 && mit <= N_SIZES) {
            TV_SetFont(-1, kSizes[mit - 1]);
            AppearanceChanged();
            SetSizeVar(kSizes[mit - 1]);
        } else if (mit == VIEW_PS1_PLAIN) {
            SetVarFromMenu("PS1", "\\w $ ");
        } else if (mit == VIEW_INVERSE_ITEM) {
            /* Through the VARIABLE, not straight to TV_SetInverse.
             * The menu is a front end onto $SCREEN, so the two cannot
             * report different things -- and `echo $SCREEN` tells you
             * what the window is actually doing. */
            const char *now = TV_GetInverse() ? "black-on-white"
                                              : "white-on-black";
            SetVarFromMenu("SCREEN", now);
            ApplyScreenVar(now);
        }
    }
    HiliteMenu(0);
}

/* ------------------------------------------------------------------ */
/* Event handling                                                      */
/* ------------------------------------------------------------------ */

/* Handles one event. Returns 1 if it was a Return keypress, so the
 * nested read loop can tell when a line is ready. */
static int HandleEvent(EventRecord *ev, int forRead) {
    switch (ev->what) {
    case kHighLevelEvent:
        mac_ae_event(ev);
        if (mac_ae_quit_requested()) gQuit = 1;   /* Shut Down, `kill` */
        break;
    case mouseDown: {
        WindowPtr w;
        short part = FindWindow(ev->where, &w);
        if (part == inMenuBar) { DoMenu(MenuSelect(ev->where)); break; }
        if (w != gWindow) break;
        if (part == inDrag) {
            Rect bounds = qd.screenBits.bounds;
            DragWindow(gWindow, ev->where, &bounds);
            break;
        }
        if (part == inGrow) {
            /* Free resizing by dragging the size box, clamped to the
             * screen. A window can be made any size between the
             * minimum below and the screen; the presets are shortcuts,
             * not the only options. */
            Rect limits;
            long newSize;
            short maxW, maxH;
            ScreenLimits(&maxW, &maxH);
            SetRect(&limits, 240, 160, (short)(maxW + 1), (short)(maxH + 1));
            newSize = GrowWindow(gWindow, ev->where, &limits);
            if (newSize) {
                gProfile = -1;
                ApplyWindowSize(LoWord(newSize), HiWord(newSize));
                SyncViewMenu();
            }
            break;
        }
        if (part == inGoAway) {
            if (TrackGoAway(gWindow, ev->where)) gQuit = 1;
            break;
        }
        if (part == inContent) {
            Point pt = ev->where;
            SetPort(gWindow);
            GlobalToLocal(&pt);
            if (PtInRect(pt, &gScrollRect)) {
                TV_HandleScrollbarClick(pt);
            } else if (PtInRect(pt, &gInputTextRect)) {
                /* Selection HILITES by inverting what is on screen, so
                 * it can only be seen if ink and paper differ in the
                 * first place. Setting known-good colours before the
                 * click is what makes "selected text is visible" a
                 * property rather than a coincidence. */
                ApplyInputColors();
                TEClick(pt, false, gInputTE);
            }
        }
        break;
    }
    case keyDown:
    case autoKey: {
        char c = (char)(ev->message & charCodeMask);
        if (ev->modifiers & cmdKey) {
            DoMenu(MenuKey(c));
            break;
        }
        if (c == '\r' || c == 3) return 1;    /* Return or Enter */
        /* Up/down walk the shell's history into the input box. */
        if (c == 30 || c == 31) {             /* up / down arrow */
            const char *h;
            int want = (c == 30) ? gHistPos + 1 : gHistPos - 1;
            if (want < 0) want = 0;
            if (want == 0) { gHistPos = 0; ClearInput(); break; }
            h = sh_history_recall(want);
            if (h) { gHistPos = want; SetInputText(h); }
            break;
        }
        gHistPos = 0;
        ApplyInputColors();
        TEKey(c, gInputTE);
        break;
    }
    case updateEvt:
        if ((WindowPtr)ev->message == gWindow) {
            BeginUpdate(gWindow);
            SetPort(gWindow);
            ApplyInputColors();
            EraseRect(&gWindow->portRect);
            TV_Redraw();
            DrawInputFrame();
            DrawPrompt();
            ApplyInputColors();
            TEUpdate(&gInputTextRect, gInputTE);
            ForeColor(33); BackColor(30);   /* controls want normal ink */
            DrawControls(gWindow);
            EndUpdate(gWindow);
        }
        break;
    case activateEvt:
        if ((WindowPtr)ev->message == gWindow) {
            if (ev->modifiers & activeFlag) TEActivate(gInputTE);
            else TEDeactivate(gInputTE);
        }
        break;
    default:
        break;
    }
    (void)forRead;
    return 0;
}

/* Mid-script `read`: pump events until Return, so the window keeps
 * redrawing while a script waits for input. */
static int NativeReadLine(char *out, int cap) {
    EventRecord ev;
    ClearInput();
    while (!gQuit) {
        if (WaitNextEvent(everyEvent, &ev, 10L, NULL)) {
            if (HandleEvent(&ev, 1)) {
                GetInputText(out, cap);
                ClearInput();
                return 1;
            }
        }
        /* The caret is drawn by inverting, so it too needs ink and
         * paper to differ to be visible at all. */
        ApplyInputColors();
        TEIdle(gInputTE);
    }
    return 0;
}

/* ------------------------------------------------------------------ */

static void SubmitLine(void) {
    char line[SH_MAX_LINE + 1];
    /* Sized for the PROMPT as well as the line, and written with
     * snprintf. $PS1 can now expand to a full path twice over plus
     * colour escapes -- far more than the 96 bytes this allowed when
     * the prompt was always "<cwd> $ " -- and sprintf would have run
     * off the end of the stack frame. */
    char echo[SH_MAX_LINE + SH_PATH_MAX * 2 + 16];

    GetInputText(line, sizeof(line));
    ClearInput();
    gHistPos = 0;

    snprintf(echo, sizeof(echo), "%s%s", sh_prompt(), line);
    sh_out(echo);

    if (sh_run_line(line)) gQuit = 1;

    /* The prompt may have changed (cd), so redraw that strip. */
    SetPort(gWindow);
    DrawInputFrame();
    DrawPrompt();
    ApplyInputColors();
    TEUpdate(&gInputTextRect, gInputTE);
    ForeColor(33); BackColor(30);
}

int main(void) {
    EventRecord ev;
    Rect winRect;
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("MacShellNative");
#ifdef MAC_PORT
#endif

    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    mac_ae_init();

    /* Start at the largest profile that fits, rather than a fixed
     * rectangle that is too big for a Plus and too small for anything
     * modern. */
    gProfile = PickAutoProfile();
    gWinW = kProfiles[gProfile].w;
    gWinH = kProfiles[gProfile].h;
    SetRect(&winRect, OUTER_MARGIN, MENUBAR_H + TITLEBAR_H,
            (short)(OUTER_MARGIN + gWinW),
            (short)(MENUBAR_H + TITLEBAR_H + gWinH));
    /* NewWindow, not NewCWindow: Color QuickDraw is absent on a 68000
     * Mac and NewCWindow would fail there. */
    gWindow = NewWindow(NULL, &winRect, "\pmacshell", true,
                        documentProc, (WindowPtr)-1L, true, 0);
    if (!gWindow) return 1;
    SetPort(gWindow);
    {
        /* Ask the Font Manager for Monaco BY NAME rather than using a
         * `monaco` constant: Retro68's Universal Interfaces do not
         * define the old lowercase font names (they are kFontIDMonaco
         * there), and a name lookup works on every System regardless.
         * GetFNum leaves the number at 0 -- the system font -- when the
         * name is unknown, which is exactly the fallback we want. */
        short fnum = 0;
        GetFNum("\pMonaco", &fnum);
        TextFont(fnum);
        TextSize(9);
    }

    SetupMenus();
    LayoutWindow();

    gScroll = NewControl(gWindow, &gScrollRect, "\p", true,
                         0, 0, 0, scrollBarProc, 0L);
    gInputTE = TENew(&gInputTextRect, &gInputTextRect);
    TEActivate(gInputTE);

    TV_Init(gWindow, gTranscriptRect, gScroll);

    /* AFTER TV_Init, not in SetupMenus.
     *
     * The widget adopts the port's font and size in TV_Init, so before
     * that call TV_GetFontSize() answers 0 -- a fresh GrafPort reports
     * txSize 0 meaning "the default" rather than the size in effect.
     * Seeding from SetupMenus therefore wrote $FONTSIZE=0 while the
     * window was plainly showing 9 point, and $FONT was never written
     * at all. The variables are only true once the widget knows. */
    SeedAppearanceVars();

    sh_set_reader(NativeReadLine);
    sh_set_clear(TV_Clear);
    sh_init();
    bt_mark("shell up");

    SetPort(gWindow);
    DrawInputFrame();
    DrawPrompt();

    while (!gQuit) {
        if (WaitNextEvent(everyEvent, &ev, 10L, NULL)) {
            if (HandleEvent(&ev, 0)) SubmitLine();
        }
        TEIdle(gInputTE);
    }
    return 0;
}
