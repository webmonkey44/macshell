/*
 * tetrisNative.c -- Classic Mac OS Tetris, pure native QuickDraw/Window
 * Manager build (Retro68), no RetroConsole / stdio dependency at all.
 *
 * This shares the exact same BSD-tetris core game logic as tetris/
 * (the shapes[] rotation table, fits_in/place collision+placement,
 * genbag/randshape 7-bag randomizer, elide line-clearing), but the
 * surrounding architecture is rebuilt to avoid the two latency/input
 * problems the CONSOLE-linked build had:
 *
 *   1. There is exactly ONE window here, and it's never competing
 *      with a separate stdio console window for keyboard focus --
 *      the game window is the only window, and "play again?" /
 *      messages use native modal Dialogs, which the Mac Toolbox
 *      itself keeps correctly focused.
 *
 *   2. Every event is fetched exactly once per loop iteration (a
 *      single WaitNextEvent call routes to menu handling, game keys,
 *      or window updates), so no event is ever silently consumed by
 *      one piece of code before another piece of code that needed it
 *      gets a chance to see it.
 *
 * It also redraws far less per frame: only the falling piece's own
 * cells are erased/redrawn on an ordinary move or a gravity step
 * (DrawPieceCells/ErasePieceCells), rather than clearing and
 * redrawing the entire board ~230 cells at a time. Full-board redraws
 * (DrawBoardFull) only happen at startup, after a piece lands/line
 * clears, and on a genuine window update event.
 */

#ifdef MAC_PORT
#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Menus.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <TextEdit.h>
#include <OSUtils.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "mac_compat.h"
#include "debuglog.h"
#include "boottrace.h"
#include "config.h"

#ifndef HiWord
#define HiWord(x) ((short)(((unsigned long)(x)>>16)&0xFFFF))
#endif
#ifndef LoWord
#define LoWord(x) ((short)((unsigned long)(x)&0xFFFF))
#endif
#ifndef OpenDeskAcc
#define OpenDeskAcc(x) ((void)0)
#endif

#define B_COLS 12
#define B_ROWS 23
#define B_SIZE (B_ROWS * B_COLS)

typedef unsigned char cell;
cell board[B_SIZE];

#define D_FIRST 0
#define D_LAST 22
#define A_FIRST 3
#define A_LAST 21
#define PLAY_FIRST 2   /* rows 0-1 are permanently sealed ceiling (see
                        * setup_board()) -- elide() must never scan them,
                        * or every landing spuriously "clears" them as if
                        * they were player-completed lines. */

/* Layout geometry used to be a set of compile-time #defines all
 * derived from a single CELL_SIZE constant -- that fixed the
 * "score/help text position" bugs, but it meant the window was still
 * one fixed size no matter what screen it actually ran on. This is
 * now a small table of named size profiles (cell size, font size,
 * and spacing all bundled together) applied at runtime: chosen
 * automatically at startup by measuring the real screen via
 * qd.screenBits.bounds, and swappable afterward from the View menu.
 * Everything below that used to be a #define is now a variable
 * recomputed by RecomputeLayout() whenever the profile changes. */
typedef struct {
    const char *name;
    int cellSize;
    int fontSize;
    int headerH;
    int footerH;
    int margin;
} SizeProfile;

static const SizeProfile kProfiles[] = {
    { "Tiny",   8,  9,  14, 26, 6  },
    { "Small",  10, 9,  16, 30, 8  },
    { "Medium", 14, 12, 20, 38, 10 },
    { "Large",  18, 12, 24, 44, 12 },
    { "Huge",   24, 18, 30, 56, 16 },
};
#define NUM_PROFILES ((int)(sizeof(kProfiles) / sizeof(kProfiles[0])))

#define MENUBAR_H    20
#define TITLEBAR_H   20
#define OUTER_MARGIN 20

static int gProfile   = 1;  /* index into kProfiles; Small until RecomputeLayout() runs */
static int gCellSize  = 10;
static int gFontSize  = 9;
static int gHeaderH   = 16;
static int gFooterH   = 30;
static int gMargin    = 8;
static int gBoardW, gBoardH, gWindowW, gWindowH, gBoardLeft, gBoardTop;
static MenuHandle gAppleMenu, gGameMenu, gViewMenu;

static void DrawBoardFull(void);  /* defined later; ApplyProfile needs it */

struct shape {
    int rot;
    int off[3];
};

/* Identical to tetris/tetris.c's table. shapes[0..6] are the head of
 * each tetromino's rotation cycle -- verified by tracing shapes[i].rot
 * as a permutation: it decomposes into exactly 7 disjoint cycles, one
 * per piece, headed at indices 0-6. */
const struct shape shapes[] = {
    {7, {-B_COLS-1, -B_COLS, 1}},
    {8, {-B_COLS, -B_COLS+1, -1}},
    {9, {-1, 1, B_COLS}},
    {3, {-B_COLS-1, -B_COLS, -1}},
    {12, {-1, B_COLS-1, 1}},
    {15, {-1, B_COLS+1, 1}},
    {18, {-1, 1, 2}},
    {0, {-B_COLS, -1, B_COLS-1}},
    {1, {-B_COLS, 1, B_COLS+1}},
    {10, {-B_COLS, 1, B_COLS}},
    {11, {-B_COLS, -1, 1}},
    {2, {-B_COLS, -1, B_COLS}},
    {13, {-B_COLS, B_COLS, B_COLS+1}},
    {14, {-B_COLS+1, -1, 1}},
    {4, {-B_COLS-1, -B_COLS, B_COLS}},
    {16, {-B_COLS+1, -B_COLS, B_COLS}},
    {17, {-B_COLS-1, 1, -1}},
    {5, {-B_COLS, B_COLS, B_COLS-1}},
    {6, {-B_COLS, B_COLS, 2*B_COLS}}
};

const struct shape *curshape;
const struct shape *nextshape;
const struct shape *holdshape;
int hold_flag = 0;
int switched = 0;

/* Tracks what's currently drawn on screen for the falling piece, so
 * UpdatePieceDisplay() only has to touch the cells that changed. */
static const struct shape *prevShape = NULL;
static int prevPos = -1;

#define bagsize 7
const struct shape *bag[bagsize];
int bagptr = bagsize;
int usebag = 1;

int score = 0;
int gLevel = 2;
int usehold = 1;

WindowPtr gWindow;
Rect gBoardRect;
Boolean gDone = false;
long gLastTick = 0;
int pos = 0;

static int debugOn = 1;
static const char debuggingLog[] = "tetrisNative.log";
static const char configFile[] = "tetrisNative.ini";

/* ==================== Runtime layout sizing ==================== */

/* Recomputes every derived dimension (board rect, window size) from
 * the current profile's cell size / spacing. Called whenever the
 * profile changes, and once at startup. */
static void RecomputeLayout(void) {
    dlog_write_chk(debugOn, "RecomputeLayout %s", MAC_ARCH_STR);
    gBoardW = B_COLS * gCellSize;
    gBoardH = (D_LAST - D_FIRST) * gCellSize;
    gWindowW = gBoardW + 2 * gMargin;
    if (gWindowW < 200)
        gWindowW = 200;
    gBoardLeft = (gWindowW - gBoardW) / 2;
    gBoardTop = gMargin + gHeaderH;
    gWindowH = gBoardTop + gBoardH + gFooterH + gMargin;

    gBoardRect.left = gBoardLeft;
    gBoardRect.top = gBoardTop;
    gBoardRect.right = gBoardLeft + gBoardW;
    gBoardRect.bottom = gBoardTop + gBoardH;
}

/* Would this profile's window actually fit within availW x availH? */
static int ProfileFits(int idx, int availW, int availH) {
    dlog_write_chk(debugOn, "ProfileFits %s", MAC_ARCH_STR);
    int w = B_COLS * kProfiles[idx].cellSize + 2 * kProfiles[idx].margin;
    if (w < 200)
        w = 200;
    int h = kProfiles[idx].margin + kProfiles[idx].headerH
          + (D_LAST - D_FIRST) * kProfiles[idx].cellSize
          + kProfiles[idx].footerH + kProfiles[idx].margin;
    return (w <= availW && h <= availH);
}

/* Picks the largest profile that actually fits the real screen this
 * copy happens to be running on -- anywhere from a classic 512x342
 * Mac up to a much larger display, without needing a compile-time
 * guess either way. */
static int PickAutoProfile(void) {
    dlog_write_chk(debugOn, "PickAutoProfile %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    Rect screen = qd.screenBits.bounds;
    int availW = (screen.right - screen.left) - 2 * OUTER_MARGIN;
    int availH = (screen.bottom - screen.top) - MENUBAR_H - TITLEBAR_H - 2 * OUTER_MARGIN;
    int idx;
    for (idx = NUM_PROFILES - 1; idx >= 0; idx--) {
        if (ProfileFits(idx, availW, availH))
            return idx;
    }
#endif
    return 0;  /* Tiny always fits even the smallest classic screen */
}

/* Puts a checkmark next to whichever profile is currently active,
 * clearing any previous checkmark -- standard Mac convention for
 * showing the current setting in a menu of mutually-exclusive
 * choices. */
static void UpdateViewMenuCheckmarks(void) {
    dlog_write_chk(debugOn, "UpdateViewMenuCheckmarks %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    if (!gViewMenu)
        return;
    int i;
    for (i = 0; i < NUM_PROFILES; i++)
        CheckItem(gViewMenu, i + 1, false);
    CheckItem(gViewMenu, gProfile + 1, true);
#endif
}

/* Switches to a new profile: recomputes geometry, and if the window
 * already exists, resizes/repositions it and redraws immediately
 * rather than waiting on an update event. */
static void ApplyProfile(int idx) {
    dlog_write_chk(debugOn, "ApplyProfile %s", MAC_ARCH_STR);
    if (idx < 0) idx = 0;
    if (idx >= NUM_PROFILES) idx = NUM_PROFILES - 1;

    gProfile  = idx;
    gCellSize = kProfiles[idx].cellSize;
    gFontSize = kProfiles[idx].fontSize;
    gHeaderH  = kProfiles[idx].headerH;
    gFooterH  = kProfiles[idx].footerH;
    gMargin   = kProfiles[idx].margin;
    RecomputeLayout();
    UpdateViewMenuCheckmarks();

#ifdef MAC_PORT
    if (gWindow) {
        MoveWindow(gWindow, OUTER_MARGIN, MENUBAR_H + 4, false);
        SizeWindow(gWindow, gWindowW, gWindowH, true);
        SetPort(gWindow);
        TextFont(systemFont); TextSize(gFontSize);
        prevShape = NULL;
        EraseRect(&gWindow->portRect);
        DrawBoardFull();
    }
#endif
}

/* ==================== Debug helpers ==================== */

static void DebugAlert(const char *text)
{
    dlog_write_chk(debugOn, "DebugAlert %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    Str255 pstr;
    DialogPtr dlg;
    short item;

    if (!text)
        text = "";

    pstr[0] = (unsigned char)strlen(text);
    if (pstr[0] > 255)
        pstr[0] = 255;
    memcpy(&pstr[1], text, pstr[0]);

    ParamText(pstr, NULL, NULL, NULL);

    dlg = GetNewDialog(129, NULL, (WindowPtr)-1L);
    if (dlg == NULL)
        return;

    ModalDialog(NULL, &item);
    DisposeDialog(dlg);
#else
    (void)text;
#endif
}

static void DebugAlert_chk(int enabled, const char *text)
{
    dlog_write_chk(debugOn, "DebugAlert_chk %s", MAC_ARCH_STR);
    if (enabled != 1)
        return;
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

static void handle_menu(long mc) {
    dlog_write_chk(debugOn, "handle_menu %s", MAC_ARCH_STR);
    short mid = HiWord(mc), mit = LoWord(mc);
    if (mid == 128) {
        if (mit == 1) show_about();
        else { Str255 n; GetMenuItemText(gAppleMenu, mit, n); OpenDeskAcc(n); }
    } else if (mid == 129) {
        if (mit == 1) { /* New Game */ gDone = true; }
        else if (mit == 3) ExitToShell();
    } else if (mid == 130) {
        if (mit >= 1 && mit <= NUM_PROFILES) {
            dlog_write_chk(debugOn, "handle_menu view-profile-select %s", MAC_ARCH_STR);
            ApplyProfile(mit - 1);
        } else if (mit == NUM_PROFILES + 2) {  /* past the separator: Fit to Screen */
            dlog_write_chk(debugOn, "handle_menu view-fit-to-screen %s", MAC_ARCH_STR);
            ApplyProfile(PickAutoProfile());
        }
    }
    HiliteMenu(0);
}
#else
static void mac_init_toolbox(void) { dlog_write_chk(debugOn, "mac_init_toolbox %s", MAC_ARCH_STR); }
static void setup_menus(void) { dlog_write_chk(debugOn, "setup_menus %s", MAC_ARCH_STR); }
#endif

/* ==================== Game Logic ==================== */

void setup_board(void) {
    dlog_write_chk(debugOn, "setup_board %s", MAC_ARCH_STR);
    int i;
    for (i = 0; i < B_SIZE; i++)
        board[i] = (i <= (2 * B_COLS) || (i % B_COLS) < 2 || (i % B_COLS) == B_COLS - 1);
}

int fits_in(const struct shape *shape, int p) {
    int *o = (int *)shape->off;
    if (board[p] || board[p + *o++] || board[p + *o++] || board[p + *o])
        return 0;
    return 1;
}

void place(const struct shape *shape, int p, int onoff) {
    int *o = (int *)shape->off;
    board[p] = onoff;
    board[p + *o++] = onoff;
    board[p + *o++] = onoff;
    board[p + *o] = onoff;
}

void genbag(void) {
    dlog_write_chk(debugOn, "genbag %s", MAC_ARCH_STR);
    int i, j;
    for (i = 0; i < bagsize; i++)
        bag[i] = &shapes[i];
    for (i = bagsize - 1; i > 0; i--) {
        j = rand() % (i + 1);
        const struct shape *tmp = bag[i];
        bag[i] = bag[j];
        bag[j] = tmp;
    }
    bagptr = 0;
}

const struct shape *randshape(void) {
    dlog_write_chk(debugOn, "randshape %s", MAC_ARCH_STR);
    if (!usebag)
        return &shapes[rand() % (sizeof(shapes) / sizeof(shapes[0]))];
    if (bagptr >= bagsize)
        genbag();
    return bag[bagptr++];
}

static void elide(void) {
    dlog_write_chk(debugOn, "elide %s", MAC_ARCH_STR);
    int row, col, full, r;
    for (row = PLAY_FIRST; row < D_LAST; row++) {
        full = 1;
        for (col = 2; col < B_COLS - 1; col++) {
            if (!board[row * B_COLS + col]) { full = 0; break; }
        }
        if (!full)
            continue;

        for (r = row; r > PLAY_FIRST; r--)
            memcpy(&board[r * B_COLS], &board[(r - 1) * B_COLS],
                   B_COLS * sizeof(cell));
        for (col = 2; col < B_COLS - 1; col++)
            board[PLAY_FIRST * B_COLS + col] = 0;

        score += 10;
    }
}

/* ==================== Drawing ==================== */

void DrawCell(int row, int col, int val) {
    Rect r;
    int vrow = row - D_FIRST;  /* 0-based visible row, independent of D_FIRST's value */
    SetRect(&r, gBoardRect.left + col*gCellSize, gBoardRect.top + vrow*gCellSize,
                 gBoardRect.left + (col+1)*gCellSize, gBoardRect.top + (vrow+1)*gCellSize);
    if (val == 0) {
        EraseRect(&r); FrameRect(&r);
    } else {
        ForeColor(blackColor); PaintRect(&r);
        if (val == 2) { ForeColor(whiteColor); FrameRect(&r); }
    }
}

/* Redraws just the falling piece's cells: erase wherever it used to
 * be (restoring whatever board[] actually holds there -- always 0,
 * since a live piece is never permanently stamped into board[]), then
 * draw it at its current position. This is the dirty-rect win: a
 * plain move/rotate/soft-drop touches at most 8 cells instead of the
 * whole board. */
static void ErasePieceCells(void) {
    if (!prevShape)
        return;
    int *o = (int *)prevShape->off;
    int p0 = prevPos, p1 = prevPos + *o++, p2 = prevPos + *o++, p3 = prevPos + *o;
    DrawCell(p0 / B_COLS, p0 % B_COLS, board[p0]);
    DrawCell(p1 / B_COLS, p1 % B_COLS, board[p1]);
    DrawCell(p2 / B_COLS, p2 % B_COLS, board[p2]);
    DrawCell(p3 / B_COLS, p3 % B_COLS, board[p3]);
}

static void DrawPieceCells(void) {
    int *o = (int *)curshape->off;
    int p0 = pos, p1 = pos + *o++, p2 = pos + *o++, p3 = pos + *o;
    DrawCell(p0 / B_COLS, p0 % B_COLS, 2);
    DrawCell(p1 / B_COLS, p1 % B_COLS, 2);
    DrawCell(p2 / B_COLS, p2 % B_COLS, 2);
    DrawCell(p3 / B_COLS, p3 % B_COLS, 2);
    prevShape = curshape;
    prevPos = pos;
}

static void UpdatePieceDisplay(void) {
    ErasePieceCells();
    DrawPieceCells();
}

static void DrawScore(void) {
    Rect scoreRect;
    SetRect(&scoreRect, 0, 0, gWindowW, gHeaderH + gMargin);
    EraseRect(&scoreRect);
    MoveTo(gBoardLeft, gMargin + gFontSize + 2); DrawString("\pScore:");
    {
        char tmp[16];
        unsigned char pbuf[16];
        int n = sprintf(tmp, "%d", score);
        if (n > 15) n = 15;
        pbuf[0] = (unsigned char)n;
        memcpy(&pbuf[1], tmp, (size_t)n);
        MoveTo(gBoardLeft + gFontSize * 6, gMargin + gFontSize + 2); DrawString(pbuf);
    }
}

static void DrawHelp(void) {
    dlog_write_chk(debugOn, "DrawHelp %s", MAC_ARCH_STR);
    int lineH = gFontSize + 4;
    MoveTo(gMargin, gBoardRect.bottom + lineH);
    DrawString("\pJ/K/L=move/rot  Space=drop");
    MoveTo(gMargin, gBoardRect.bottom + 2 * lineH);
    DrawString("\pH=hold  P=pause  Q=quit");
}

/* Full board redraw -- only used at startup, right after a piece
 * lands/lines clear (since elide() can shift many rows at once), and
 * on a genuine window update event. Everything else uses the
 * cheaper UpdatePieceDisplay(). */
static void DrawBoardFull(void) {
    dlog_write_chk(debugOn, "DrawBoardFull %s", MAC_ARCH_STR);
    int i, j;
    SetPort(gWindow);
    EraseRect(&gBoardRect);

    for (j = D_FIRST; j < D_LAST; j++)
        for (i = 0; i < B_COLS; i++)
            DrawCell(j, i, board[j * B_COLS + i]);

    prevShape = NULL;  /* force the next UpdatePieceDisplay to redraw cleanly */
    DrawPieceCells();

    DrawScore();
    DrawHelp();
}

/* ==================== Pause / Play-again ==================== */

static void PauseUntilKey(void) {
    dlog_write_chk(debugOn, "PauseUntilKey %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    EventRecord e;
    for (;;) {
        if (WaitNextEvent(everyEvent, &e, 30, NULL)) {
            if (e.what == keyDown || e.what == autoKey)
                break;
            if (e.what == updateEvt) {
                BeginUpdate(gWindow); DrawBoardFull(); EndUpdate(gWindow);
            }
        }
    }
#endif
}

/* Native "play again?" dialog -- deliberately not stdio. printf and
 * getchar() would go through a completely separate console window
 * that has no reason to have keyboard focus just because we're now
 * blocked waiting on it; a Dialog is modal to this app and the
 * Toolbox keeps it correctly focused for us. */
static Boolean ShowPlayAgainDialog(void) {
    dlog_write_chk(debugOn, "ShowPlayAgainDialog %s", MAC_ARCH_STR);
#ifdef MAC_PORT
    DialogPtr d = GetNewDialog(130, NULL, (WindowPtr)-1L);
    short item = 0;
    Boolean again = false;
    if (d) {
        while (item != 1 && item != 2)
            ModalDialog(NULL, &item);
        again = (item == 1);
        DisposeDialog(d);
    }
    dlog_write_chk(debugOn, "ShowPlayAgainDialog result %s", again ? "yes" : "no");
    return again;
#else
    return false;
#endif
}

/* ==================== Key handling ==================== */

void HandleKeyNative(char c) {
    c = (char)tolower((unsigned char)c);

    switch (c) {
        case 'j':  /* move left */
            if (fits_in(curshape, pos - 1)) {
                pos -= 1;
                UpdatePieceDisplay();
            }
            break;

        case 'l':  /* move right */
            if (fits_in(curshape, pos + 1)) {
                pos += 1;
                UpdatePieceDisplay();
            }
            break;

        case 'k': {  /* rotate */
            const struct shape *rotated = &shapes[curshape->rot];
            if (fits_in(rotated, pos)) {
                curshape = rotated;
                UpdatePieceDisplay();
            }
            break;
        }

        case ' ':  /* hard drop */
            dlog_write_chk(debugOn, "HandleKeyNative hard-drop %s", MAC_ARCH_STR);
            while (fits_in(curshape, pos + B_COLS))
                pos += B_COLS;
            place(curshape, pos, 1);
            score += 2;
            elide();
            switched = 0;
            curshape = nextshape;
            nextshape = randshape();
            pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
            gLastTick = TickCount();
            DrawBoardFull();
            if (!fits_in(curshape, pos)) {
                dlog_write_chk(debugOn, "HandleKeyNative game-over-on-spawn %s", MAC_ARCH_STR);
                gDone = true;
            }
            break;

        case 'h':  /* hold */
            dlog_write_chk(debugOn, "HandleKeyNative hold %s", MAC_ARCH_STR);
            if (usehold && !switched) {
                if (!hold_flag) {
                    holdshape = curshape;
                    hold_flag = 1;
                    curshape = nextshape;
                    nextshape = randshape();
                } else {
                    const struct shape *tmp = holdshape;
                    holdshape = curshape;
                    curshape = tmp;
                }
                pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
                switched = 1;
                DrawBoardFull();
                if (!fits_in(curshape, pos)) {
                    dlog_write_chk(debugOn, "HandleKeyNative game-over-on-hold-swap %s", MAC_ARCH_STR);
                    gDone = true;
                }
            }
            break;

        case 'p':  /* pause */
            dlog_write_chk(debugOn, "HandleKeyNative pause %s", MAC_ARCH_STR);
            PauseUntilKey();
            break;

        case 'q':  /* quit */
            dlog_write_chk(debugOn, "HandleKeyNative quit %s", MAC_ARCH_STR);
            gDone = true;
            break;

        default:
            dlog_write_chk(debugOn, "HandleKeyNative unrecognized-key %s", MAC_ARCH_STR);
            return;
    }
}

/* ==================== Game Loop ==================== */

void GameMainLoopNative(void) {
    dlog_write_chk(debugOn, "GameMainLoopNative %s", MAC_ARCH_STR);
    setup_board();
    srand((unsigned int)TickCount());
    curshape = randshape();
    nextshape = randshape();
    pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
    prevShape = NULL;
    prevPos = -1;
    gLastTick = TickCount();
    DrawBoardFull();

#ifdef MAC_PORT
    while (!gDone) {
        /* Exactly one event fetch per iteration -- see the file
         * header comment for why this matters. */
        EventRecord event;
        if (WaitNextEvent(everyEvent, &event, 1, NULL)) {
            switch (event.what) {
                case mouseDown: {
                    dlog_write_chk(debugOn, "GameMainLoopNative mouseDown %s", MAC_ARCH_STR);
                    WindowPtr w;
                    short part = FindWindow(event.where, &w);
                    if (part == inMenuBar)
                        handle_menu(MenuSelect(event.where));
                    else if (part == inDrag)
                        DragWindow(w, event.where, &qd.screenBits.bounds);
                    else if (part == inSysWindow)
                        SystemClick(&event, w);
                    break;
                }
                case keyDown: case autoKey:
                    if (event.modifiers & cmdKey) {
                        dlog_write_chk(debugOn, "GameMainLoopNative menu-key %s", MAC_ARCH_STR);
                        handle_menu(MenuKey((char)(event.message & charCodeMask)));
                    } else {
                        HandleKeyNative((char)(event.message & charCodeMask));
                    }
                    break;
                case updateEvt:
                    dlog_write_chk(debugOn, "GameMainLoopNative updateEvt %s", MAC_ARCH_STR);
                    BeginUpdate(gWindow); DrawBoardFull(); EndUpdate(gWindow);
                    break;
            }
        }

        long now = TickCount();
        if (now - gLastTick > (60L - gLevel * 6)) {
            gLastTick = now;
            if (fits_in(curshape, pos + B_COLS)) {
                pos += B_COLS;
                UpdatePieceDisplay();
            } else {
                dlog_write_chk(debugOn, "GameMainLoopNative piece-landed %s", MAC_ARCH_STR);
                place(curshape, pos, 1);
                score++;
                elide();
                switched = 0;
                curshape = nextshape;
                nextshape = randshape();
                pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
                DrawBoardFull();
                if (!fits_in(curshape, pos)) {
                    dlog_write_chk(debugOn, "GameMainLoopNative game-over %s", MAC_ARCH_STR);
                    gDone = true;
                }
            }
        }
    }
#endif
}

int main(void) {
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("TetrisNative");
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
            dlog_write_chk(debugOn, "tetrisNative starting on %s", MAC_ARCH_STR);
            break;
    }

#ifdef MAC_PORT
    mac_init_toolbox();
    bt_mark("toolbox up");
    dlog_write_chk(debugOn, "main after-mac_init_toolbox %s", MAC_ARCH_STR);

    setup_menus();
    bt_mark("menus up");
    dlog_write_chk(debugOn, "main after-setup_menus %s", MAC_ARCH_STR);

    ApplyProfile(PickAutoProfile());
    dlog_write_chk(debugOn, "main after-ApplyProfile-auto %s", MAC_ARCH_STR);

    Rect winRect;
    SetRect(&winRect, OUTER_MARGIN, MENUBAR_H + 4,
            OUTER_MARGIN + gWindowW, MENUBAR_H + 4 + gWindowH);
    dlog_write_chk(debugOn, "main after-SetRect-winRect %s", MAC_ARCH_STR);

    gWindow = NewWindow(NULL, &winRect, "\pTetris Native", true,
                         documentProc, (WindowPtr)-1L, true, 0);
    dlog_write_chk(debugOn, "main after-NewWindow %s", MAC_ARCH_STR);

    SetPort(gWindow);
    dlog_write_chk(debugOn, "main after-SetPort %s", MAC_ARCH_STR);

    TextFont(systemFont); TextSize(gFontSize);
    dlog_write_chk(debugOn, "main after-TextFont-TextSize %s", MAC_ARCH_STR);

    for (;;) {
        dlog_write_chk(debugOn, "main new-game %s", MAC_ARCH_STR);
        gDone = false;
        score = 0;
        GameMainLoopNative();

        if (!ShowPlayAgainDialog()) {
            dlog_write_chk(debugOn, "main quitting %s", MAC_ARCH_STR);
            break;
        }
    }
#endif

    dlog_write_chk(debugOn, "tetrisNative closing on %s", MAC_ARCH_STR);

#ifdef MAC_PORT
    ExitToShell();
#endif
    return 0;
}
