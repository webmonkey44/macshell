#ifndef HiWord
#define HiWord(x) ((short)(((unsigned long)(x)>>16)&0xFFFF))
#endif
#ifndef LoWord
#define LoWord(x) ((short)((unsigned long)(x)&0xFFFF))
#endif
#ifndef OpenDeskAcc
#define OpenDeskAcc(x) ((void)0)
#endif
/* Control Manager part-code/procID constants -- present in Universal
 * Interfaces' Controls.h on most configurations, but not exposed by
 * this toolchain's copy (possibly split into a separate header in
 * this particular Universal Interfaces revision). Values verified
 * against Inside Macintosh: Macintosh Toolbox Essentials, Control
 * Manager chapter -- these have been stable since System 1. */
#ifndef inButton
#define inButton 10
#endif
#ifndef inCheckBox
#define inCheckBox 11
#endif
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
#ifndef scrollBarProc
#define scrollBarProc 16
#endif
/*
 * spirhuntNative.c -- SpiRHunt (BSD Trek), pure native QuickDraw/TextEdit
 * build (Retro68), no RetroConsole / stdio dependency at all.
 *
 * Shares all galaxy/sector/combat logic with spirhunt/ via the
 * shared/libspirhuntcore static library -- see spirhunt_core.h.
 * Structurally identical to adventureNative.c/wumpNative.c: a
 * scrolling read-only transcript, a separate single-line input box,
 * the same size-profile system, and the same
 * single-WaitNextEvent-per-iteration event loop.
 */

#ifdef MAC_PORT
#include "boottrace.h"
#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Menus.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <TextEdit.h>
#include <Controls.h>
#include <OSUtils.h>
#endif

#include "transcript_view.h"

#include "spirhunt_core.h"

/* ==================== Runtime layout sizing ==================== */
typedef struct {
    const char *name;
    int fontSize;
    int windowW, windowH;
    int inputH;
    int margin;
} SizeProfile;

static const SizeProfile kProfiles[] = {
    { "Tiny",   9,  300, 220, 22, 6  },
    { "Small",  9,  400, 300, 24, 8  },
    { "Medium", 12, 500, 380, 28, 10 },
    { "Large",  14, 640, 460, 32, 12 },
    { "Huge",   18, 800, 600, 40, 16 },
};
#define NUM_PROFILES ((int)(sizeof(kProfiles) / sizeof(kProfiles[0])))

#define MENUBAR_H    20
#define TITLEBAR_H   20
#define OUTER_MARGIN 20
#define SCROLLBAR_W  16

static int gProfile  = 1;
static int gFontSize = 9;
static int gWindowW  = 400;
static int gWindowH  = 300;
static int gInputH   = 24;
static int gMargin   = 8;

#ifdef MAC_PORT
static WindowPtr gWindow;
static TEHandle  gInputTE;
static Rect      gTranscriptRect;
static Rect      gInputRect;      /* the framed box */
static Rect      gInputTextRect;  /* TE area, inset so text never paints over the frame */
static Rect      gScrollBarRect;
static ControlHandle gTranscriptScrollBar;
static MenuHandle gAppleMenu, gGameMenu, gViewMenu;

static void RecomputeLayout(void) {
    dlog_write_chk(debugOn, "RecomputeLayout %s", MAC_ARCH_STR);
    /* Transcript fills the window, minus margins, the scrollbar
     * (reserved along its right edge), and the input box (plus a
     * small gap) reserved at the bottom. */
    SetRect(&gTranscriptRect, gMargin, gMargin,
            gWindowW - gMargin - SCROLLBAR_W, gWindowH - gInputH - 2 * gMargin);
    SetRect(&gScrollBarRect, gWindowW - gMargin - SCROLLBAR_W - 1, gMargin - 1,
            gWindowW - gMargin + 1, gWindowH - gInputH - 2 * gMargin + 1);
    SetRect(&gInputRect, gMargin, gWindowH - gInputH - gMargin,
            gWindowW - gMargin, gWindowH - gMargin);
    /* Inset the TE area inside the frame. Previously TENew got the
     * same rect as FrameRect, so typed text and the caret painted
     * directly onto the outline and chewed holes in it. */
    gInputTextRect = gInputRect;
    InsetRect(&gInputTextRect, 4, 3);
}

static int ProfileFits(int idx, int availW, int availH) {
    dlog_write_chk(debugOn, "ProfileFits %s", MAC_ARCH_STR);
    return (kProfiles[idx].windowW <= availW && kProfiles[idx].windowH <= availH);
}

static int PickAutoProfile(void) {
    dlog_write_chk(debugOn, "PickAutoProfile %s", MAC_ARCH_STR);
    Rect screen = qd.screenBits.bounds;
    int availW = (screen.right - screen.left) - 2 * OUTER_MARGIN;
    int availH = (screen.bottom - screen.top) - MENUBAR_H - TITLEBAR_H - 2 * OUTER_MARGIN;
    int idx;
    for (idx = NUM_PROFILES - 1; idx >= 0; idx--) {
        if (ProfileFits(idx, availW, availH))
            return idx;
    }
    return 0;
}

static void UpdateViewMenuCheckmarks(void) {
    dlog_write_chk(debugOn, "UpdateViewMenuCheckmarks %s", MAC_ARCH_STR);
    if (!gViewMenu)
        return;
    int i;
    for (i = 0; i < NUM_PROFILES; i++)
        CheckItem(gViewMenu, i + 1, false);
    CheckItem(gViewMenu, gProfile + 1, true);
}

static Handle SnapshotTEText(TEHandle te, long *outLen) {
    dlog_write_chk(debugOn, "SnapshotTEText %s", MAC_ARCH_STR);
    long len = (**te).teLength;
    Handle copy = NewHandle(len);
    if (copy && len > 0) {
        HLock((**te).hText);
        HLock(copy);
        memcpy(*copy, *(**te).hText, (size_t)len);
        HUnlock(copy);
        HUnlock((**te).hText);
    }
    *outLen = len;
    return copy;
}

static void ApplyProfile(int idx) {
    dlog_write_chk(debugOn, "ApplyProfile %s", MAC_ARCH_STR);
    if (idx < 0) idx = 0;
    if (idx >= NUM_PROFILES) idx = NUM_PROFILES - 1;

    gProfile  = idx;
    gFontSize = kProfiles[idx].fontSize;
    gWindowW  = kProfiles[idx].windowW;
    gWindowH  = kProfiles[idx].windowH;
    gInputH   = kProfiles[idx].inputH;
    gMargin   = kProfiles[idx].margin;
    RecomputeLayout();
    UpdateViewMenuCheckmarks();

    if (!gWindow)
        return;

    /* The transcript is a plain line buffer owned by libnativeui, so
     * unlike the old TextEdit version there is nothing to snapshot
     * and restore across a resize -- TV_Resize() just re-measures.
     * Only the single-line input box is still a TE record. */
    long inputLen = 0;
    Handle inputCopy = gInputTE ? SnapshotTEText(gInputTE, &inputLen) : NULL;

    MoveWindow(gWindow, OUTER_MARGIN, MENUBAR_H + 4, false);
    SizeWindow(gWindow, gWindowW, gWindowH, true);
    SetPort(gWindow);
    TextFont(systemFont);
    TextSize(gFontSize);

    if (gInputTE) { TEDispose(gInputTE); gInputTE = NULL; }
    gInputTE = TENew(&gInputTextRect, &gInputTextRect);

    if (inputCopy) {
        HLock(inputCopy);
        TESetText(*inputCopy, inputLen, gInputTE);
        HUnlock(inputCopy);
        DisposeHandle(inputCopy);
        long total = (**gInputTE).teLength;
        TESetSelect(total, total, gInputTE);
    }

    EraseRect(&gWindow->portRect);
    FrameRect(&gInputRect);
    if (gTranscriptScrollBar) {
        MoveControl(gTranscriptScrollBar, gScrollBarRect.left, gScrollBarRect.top);
        SizeControl(gTranscriptScrollBar,
                    gScrollBarRect.right - gScrollBarRect.left,
                    gScrollBarRect.bottom - gScrollBarRect.top);
    }
    TV_Resize(gTranscriptRect);
    TV_Redraw();
    TEUpdate(&gInputTextRect, gInputTE);
}
#endif /* MAC_PORT */

/* ==================== Output abstraction ==================== */

void sh_puts(const char *s) {
    dlog_write_chk(debugOn, "sh_puts %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    char buf[2048];
    strncpy(buf, s, sizeof(buf) - 2);
    buf[sizeof(buf) - 2] = '\0';
    strcat(buf, "\r");
    TV_AppendText(buf);
#else
    (void)s;
#endif
}

void sh_printf(const char *fmt, ...) {
    dlog_write_chk(debugOn, "sh_printf %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    TV_AppendText(buf);
#else
    (void)fmt;
#endif
}

/* ==================== Debug helpers ==================== */

static const char debuggingLog[] = "spirhuntNative.log";
static const char configFile[] = "spirhuntNative.ini";

static void DebugAlert(const char *text)
{
    dlog_write_chk(debugOn, "DebugAlert %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    Str255 pstr;
    DialogPtr dlg;
    short item;
    if (!text) text = "";
    pstr[0] = (unsigned char)strlen(text);
    if (pstr[0] > 255) pstr[0] = 255;
    memcpy(&pstr[1], text, pstr[0]);
    ParamText(pstr, NULL, NULL, NULL);
    dlg = GetNewDialog(129, NULL, (WindowPtr)-1L);
    if (dlg == NULL) return;
    ModalDialog(NULL, &item);
    DisposeDialog(dlg);
#else
    (void)text;
#endif
}

static void DebugAlert_chk(int enabled, const char *text)
{
    dlog_write_chk(debugOn, "DebugAlert_chk %s", MAC_ARCH_STR);
    if (enabled != 1) return;
    DebugAlert(text);
}

/* ==================== Mac Toolbox ==================== */
#ifdef MAC_PORT

static void mac_init_toolbox(void) {
    dlog_write_chk(debugOn, "mac_init_toolbox %s", MAC_ARCH_STR);
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    FlushEvents(everyEvent, 0);
    srand((unsigned int)TickCount());
}

static void show_about(void) {
    dlog_write_chk(debugOn, "show_about %s", MAC_ARCH_STR);
    DialogPtr d = GetNewDialog(128, NULL, (WindowPtr)-1L);
    short item;
    if (d) { ModalDialog(NULL, &item); DisposeDialog(d); }
}

static void setup_menus(void) {
    dlog_write_chk(debugOn, "setup_menus %s", MAC_ARCH_STR);
    Handle mb = GetNewMBar(128);
    SetMenuBar(mb);
    gAppleMenu = GetMenuHandle(128);
    AppendResMenu(gAppleMenu, 'DRVR');
    gGameMenu = GetMenuHandle(129);
    gViewMenu = GetMenuHandle(130);
    DrawMenuBar();
}

static void BeginNewGame(void);

static void handle_menu(long mc) {
    dlog_write_chk(debugOn, "handle_menu %s", MAC_ARCH_STR);
    short mid = HiWord(mc), mit = LoWord(mc);
    if (mid == 128) {
        if (mit == 1) show_about();
        else { Str255 n; GetMenuItemText(gAppleMenu, mit, n); OpenDeskAcc(n); }
    } else if (mid == 129) {
        if (mit == 1) BeginNewGame();
        else if (mit == 3) ExitToShell();
    } else if (mid == 130) {
        if (mit >= 1 && mit <= NUM_PROFILES) {
            dlog_write_chk(debugOn, "handle_menu view-profile-select %s", MAC_ARCH_STR);
            ApplyProfile(mit - 1);
        } else if (mit == NUM_PROFILES + 2) {
            dlog_write_chk(debugOn, "handle_menu view-fit-to-screen %s", MAC_ARCH_STR);
            ApplyProfile(PickAutoProfile());
        }
    }
    HiliteMenu(0);
}

static void SetupWindow(void) {
    dlog_write_chk(debugOn, "SetupWindow %s", MAC_ARCH_STR);
    Rect winRect;
    SetRect(&winRect, OUTER_MARGIN, MENUBAR_H + 4,
            OUTER_MARGIN + gWindowW, MENUBAR_H + 4 + gWindowH);
    gWindow = NewWindow(NULL, &winRect, "\pSpiRHunt", true,
                         documentProc, (WindowPtr)-1L, true, 0);
    SetPort(gWindow);
    TextFont(systemFont);
    TextSize(gFontSize);

    gInputTE = TENew(&gInputTextRect, &gInputTextRect);
    gTranscriptScrollBar = NewControl(gWindow, &gScrollBarRect, "\p", true,
                                       0, 0, 0, scrollBarProc, 0);
    TV_Init(gWindow, gTranscriptRect, gTranscriptScrollBar);
    FrameRect(&gInputRect);
}
#endif /* MAC_PORT */

/* ==================== Input box -> game turn ==================== */

#define LINE_BUF_SIZE 256
static char gLineBuf[LINE_BUF_SIZE];
static int  gLineLen = 0;

typedef enum { STATE_PLAYING, STATE_PLAY_AGAIN, STATE_DONE } GameState;
static GameState gState = STATE_PLAYING;

static void BeginNewGame(void) {
    dlog_write_chk(debugOn, "BeginNewGame %s", MAC_ARCH_STR);
    sh_reset_world();
    gState = STATE_PLAYING;
}

#ifdef MAC_PORT
static void ClearInputField(void) {
    dlog_write_chk(debugOn, "ClearInputField %s", MAC_ARCH_STR);
    long total = (**gInputTE).teLength;
    TESetSelect(0, total, gInputTE);
    TEDelete(gInputTE);
    gLineLen = 0;
}
#endif

static void HandleSubmittedLine(void) {
    dlog_write_chk(debugOn, "HandleSubmittedLine %s", MAC_ARCH_STR);
    gLineBuf[gLineLen] = '\0';
    char first = (char)tolower((unsigned char)gLineBuf[0]);

    sh_printf("\n> %s\n", gLineBuf);

    switch (gState) {
        case STATE_PLAYING: {
            dlog_write_chk(debugOn, "HandleSubmittedLine playing %s", MAC_ARCH_STR);
            int cont = sh_feed_line(gLineBuf);
            if (!cont) {
                sh_puts("\nPlay again? (y/n)");
                gState = STATE_PLAY_AGAIN;
            }
            break;
        }
        case STATE_PLAY_AGAIN:
            dlog_write_chk(debugOn, "HandleSubmittedLine play-again-answer %s", MAC_ARCH_STR);
            if (first == 'y') {
                BeginNewGame();
            } else {
                sh_puts("\nThanks for playing SpiRHunt!");
                gState = STATE_DONE;
            }
            break;
        case STATE_DONE:
            dlog_write_chk(debugOn, "HandleSubmittedLine done %s", MAC_ARCH_STR);
            break;
    }
}

#ifdef MAC_PORT
static void HandleKeyChar(char c) {
    dlog_write_chk(debugOn, "HandleKeyChar %s", MAC_ARCH_STR);
    if (c == '\r' || c == '\n') {
        dlog_write_chk(debugOn, "HandleKeyChar return %s", MAC_ARCH_STR);
        HandleSubmittedLine();
        ClearInputField();
        return;
    }
    if (c == '\b' || c == 0x7F) {
        dlog_write_chk(debugOn, "HandleKeyChar backspace %s", MAC_ARCH_STR);
        if (gLineLen > 0) {
            gLineLen--;
            TEKey('\b', gInputTE);
        }
        return;
    }
    if (gLineLen < LINE_BUF_SIZE - 1) {
        gLineBuf[gLineLen++] = c;
        TEKey((short)c, gInputTE);
    }
}

static void MainEventLoop(void) {
    dlog_write_chk(debugOn, "MainEventLoop %s", MAC_ARCH_STR);
    while (gState != STATE_DONE) {
        EventRecord event;
        if (WaitNextEvent(everyEvent, &event, 30, NULL)) {
            switch (event.what) {
                case mouseDown: {
                    dlog_write_chk(debugOn, "MainEventLoop mouseDown %s", MAC_ARCH_STR);
                    WindowPtr w;
                    short part = FindWindow(event.where, &w);
                    if (part == inMenuBar) {
                        handle_menu(MenuSelect(event.where));
                    } else if (part == inDrag) {
                        DragWindow(w, event.where, &qd.screenBits.bounds);
                    } else if (part == inSysWindow) {
                        SystemClick(&event, w);
                    } else if (part == inContent) {
                        SetPort(gWindow);
                        Point local = event.where;
                        GlobalToLocal(&local);
                        if (PtInRect(local, &gScrollBarRect))
                            TV_HandleScrollbarClick(local);
                        else if (PtInRect(local, &gInputRect))
                            TEClick(local, (event.modifiers & shiftKey) != 0, gInputTE);
                    }
                    break;
                }
                case keyDown: case autoKey:
                    if (event.modifiers & cmdKey) {
                        dlog_write_chk(debugOn, "MainEventLoop menu-key %s", MAC_ARCH_STR);
                        handle_menu(MenuKey((char)(event.message & charCodeMask)));
                    } else {
                        HandleKeyChar((char)(event.message & charCodeMask));
                    }
                    break;
                case updateEvt:
                    dlog_write_chk(debugOn, "MainEventLoop updateEvt %s", MAC_ARCH_STR);
                    BeginUpdate(gWindow);
                    EraseRect(&gWindow->portRect);
                    FrameRect(&gInputRect);
                    TV_Redraw();
                    TEUpdate(&gInputTextRect, gInputTE);
                    EndUpdate(gWindow);
                    break;
                case activateEvt:
                    dlog_write_chk(debugOn, "MainEventLoop activateEvt %s", MAC_ARCH_STR);
                    if (event.modifiers & activeFlag) {
                        TEActivate(gInputTE);
                        if (gTranscriptScrollBar)
                            HiliteControl(gTranscriptScrollBar, 0);
                    } else {
                        TEDeactivate(gInputTE);
                        if (gTranscriptScrollBar)
                            HiliteControl(gTranscriptScrollBar, 255);
                    }
                    break;
            }
        }
    }
}
#endif /* MAC_PORT */

/* ==================== Entry point ==================== */

int main(void) {
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("SpirhuntNative");
#ifdef MAC_PORT
    MaxApplZone();
    bt_mark("MaxApplZone");
#endif
    config_select(configFile);
    debugOn = config_get_int("debug", debugOn);
    config_set_int("debug", debugOn);
    bt_mark("config read");

    switch (debugOn) {
        case 1:
            selectLog(debuggingLog, 1);
            dlog_write_chk(debugOn, "spirhuntNative starting on %s", MAC_ARCH_STR);
            break;
    }

#ifdef MAC_PORT
    mac_init_toolbox();
    bt_mark("toolbox up");
    setup_menus();
    bt_mark("menus up");

    ApplyProfile(PickAutoProfile());
    SetupWindow();
    ApplyProfile(gProfile);

    BeginNewGame();
    MainEventLoop();
#endif

    switch (debugOn) {
        case 1:
            dlog_write_chk(debugOn, "spirhuntNative closing on %s", MAC_ARCH_STR);
            break;
    }

#ifdef MAC_PORT
    ExitToShell();
#endif
    return 0;
}
