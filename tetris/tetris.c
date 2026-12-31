#ifndef HiWord
#define HiWord(x) ((short)(((unsigned long)(x)>>16)&0xFFFF))
#endif
#ifndef LoWord
#define LoWord(x) ((short)((unsigned long)(x)&0xFFFF))
#endif
#ifndef OpenDeskAcc
#define OpenDeskAcc(x) ((void)0)
#endif

/*
 * Tetris.c — Classic Mac OS port (Retro68) integrated into BSD Games Mac template
 * Based on original tetris-bsd, with Mac Toolbox menus, About box, and event loop.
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

#define B_COLS 12
#define B_ROWS 23
#define B_SIZE (B_ROWS * B_COLS)

typedef unsigned char cell;
cell board[B_SIZE];

#define D_FIRST 1
#define D_LAST 22
#define A_FIRST 3
#define A_LAST 21
#define PLAY_FIRST 2   /* rows 0-1 are permanently sealed ceiling (see
                        * setup_board()) -- elide() must never scan them,
                        * or every landing spuriously "clears" row 1 as if
                        * it were a player-completed line, inflating score
                        * by +10 on every single piece drop. */



struct shape {
    int rot;
    int off[3];
};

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

#define bagsize 7
const struct shape *bag[bagsize];
int bagptr = bagsize;
int usebag = 1;

int score = 0;
int gLevel = 2;

int useghost = 1;
int usehold = 1;

WindowPtr gWindow;
Rect gBoardRect;
Boolean gDone = false;
long gLastTick = 0;
int pos = 0;

static int debugOn=1;
static const char debuggingLog[] ="tetris.log";
static const char configFile[] ="tetris.ini";
static void DebugAlert(const char *text)
{
        dlog_write_chk(debugOn,"DebugAlert %s", MAC_ARCH_STR);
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
}
static void DebugAlert_chk(int enabled,const char *text)
{
    dlog_write_chk(debugOn,"DebugAlert_chk %s", MAC_ARCH_STR);
    if (enabled != 1)
        return;
    DebugAlert(text);
}


/* Mac Toolbox */
#ifdef MAC_PORT
static MenuHandle gAppleMenu, gGameMenu;

static void mac_init_toolbox(void) {
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    FlushEvents(everyEvent, 0);
    srand((unsigned int)TickCount());
    dlog_write_chk(debugOn,"mac_init_toolbox %s", MAC_ARCH_STR);
}

static void show_about(void) {
    DialogPtr d = GetNewDialog(128, NULL, (WindowPtr)-1L);
    short item;
    if (d) { ModalDialog(NULL, &item); DisposeDialog(d); }
        dlog_write_chk(debugOn,"show_about %s", MAC_ARCH_STR);
}

static void setup_menus(void) {
    Handle mb = GetNewMBar(128);
    SetMenuBar(mb);
    gAppleMenu = GetMenuHandle(128);
    AppendResMenu(gAppleMenu, 'DRVR');
    gGameMenu = GetMenuHandle(129);
    DrawMenuBar();
        dlog_write_chk(debugOn,"setup_menus %s", MAC_ARCH_STR);
}

static void handle_menu(long mc) {
    short mid = HiWord(mc), mit = LoWord(mc);
    if (mid == 128) {
        if (mit == 1) show_about();
        else { Str255 n; GetMenuItemText(gAppleMenu, mit, n); OpenDeskAcc(n); }
    } else if (mid == 129) {
        if (mit == 1) { /* New Game */ gDone = true; }
        else if (mit == 3) ExitToShell();
    }
    HiliteMenu(0);
        dlog_write_chk(debugOn,"handle_menu %s", MAC_ARCH_STR);
}

#else
static void mac_init_toolbox(void) {}
static void setup_menus(void) {}
#endif

/* ==================== Game Logic (unchanged) ==================== */

void setup_board(void) {
    int i;
    for (i = 0; i < B_SIZE; i++)
        board[i] = (i <= (2 * B_COLS) || (i % B_COLS) < 2);
        dlog_write_chk(debugOn,"setup_board %s", MAC_ARCH_STR);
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
        dlog_write_chk(debugOn,"genbag %s", MAC_ARCH_STR);
    /* shapes[0..6] are the head of each tetromino's rotation cycle --
     * i.e. exactly one representative "spawn" orientation per piece
     * type (verified by tracing shapes[i].rot as a permutation: it
     * decomposes into exactly 7 disjoint cycles, one per piece,
     * headed at indices 0-6). Shuffle those 7 into bag[], classic
     * "7-bag" randomizer: every piece appears exactly once before
     * any repeats. */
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
        dlog_write_chk(debugOn,"randshape %s", MAC_ARCH_STR);
    if (!usebag)
        return &shapes[rand() % (sizeof(shapes) / sizeof(shapes[0]))];
    if (bagptr >= bagsize)
        genbag();
    return bag[bagptr++];
}

static void elide(void) {
        dlog_write_chk(debugOn,"elide %s", MAC_ARCH_STR);
    int row, col, full, r;
    for (row = PLAY_FIRST; row < D_LAST; row++) {
        full = 1;
        for (col = 2; col < B_COLS; col++) {
            if (!board[row * B_COLS + col]) { full = 0; break; }
        }
        if (!full)
            continue;

        /* Shift every row above this one down by one, then clear the
         * new top playfield row (columns 2..B_COLS-1; 0/1 stay walls). */
        for (r = row; r > PLAY_FIRST; r--)
            memcpy(&board[r * B_COLS], &board[(r - 1) * B_COLS],
                   B_COLS * sizeof(cell));
        for (col = 2; col < B_COLS; col++)
            board[PLAY_FIRST * B_COLS + col] = 0;

        score += 10;
    }
}

/* ==================== Drawing ==================== */

void DrawCell(int row, int col, int val) {
    Rect r;
    SetRect(&r, gBoardRect.left + col*18, gBoardRect.top + (row-1)*18,
                 gBoardRect.left + (col+1)*18, gBoardRect.top + row*18);
    ForeColor(blackColor);      /* a piece cell leaves the pen white */
    if (val == 0) {
        EraseRect(&r); FrameRect(&r);
    } else {
        ForeColor(blackColor); PaintRect(&r);
        if (val == 2) { ForeColor(whiteColor); FrameRect(&r); }
    }
}

/* What is on screen, so a frame only redraws the cells that changed.
 * Erasing and redrawing all 200 cells every move flickered and was slow
 * on real hardware. 0xFF = unknown, forces a draw. */
static unsigned char gShown[B_SIZE];
static int gShownScore = -1;

static void DrawScore(void) {
    char tmp[16];
    unsigned char pbuf[16];
    Rect r;
    int n = sprintf(tmp, "%d", score);
    if (n > 15) n = 15;
    pbuf[0] = (unsigned char)n;
    memcpy(&pbuf[1], tmp, (size_t)n);
    SetRect(&r, 378, 46, 470, 64);
    EraseRect(&r);
    MoveTo(380, 60); DrawString(pbuf);
    gShownScore = score;
}

/* Draws the cells that differ from what is on screen. */
void DrawBoard(void) {
    int i, j;
    SetPort(gWindow);

    /* Stamp the falling piece as value 2 (white outline) so it shows
     * while airborne, and take it off again after drawing. pos is
     * always empty beforehand (fits_in), so this is safe. */
    place(curshape, pos, 2);
    for (j = D_FIRST; j < D_LAST; j++)
        for (i = 0; i < B_COLS; i++) {
            int k = j * B_COLS + i;
            if (gShown[k] != board[k]) {
                DrawCell(j, i, board[k]);
                gShown[k] = (unsigned char)board[k];
            }
        }
    place(curshape, pos, 0);
    ForeColor(blackColor);
    if (score != gShownScore) DrawScore();
}

/* Everything, after an update event or a new game. */
static void DrawBoardFull(void) {
    SetPort(gWindow);
    ForeColor(blackColor);
    EraseRect(&gWindow->portRect);
    memset(gShown, 0xFF, sizeof(gShown));
    gShownScore = -1;
    MoveTo(320, 60); DrawString("\pScore:");
    /* Help in the right-hand column: along the bottom it ran into the
     * board. */
    MoveTo(320, 110); DrawString("\pJ / L   move");
    MoveTo(320, 128); DrawString("\pK       rotate");
    MoveTo(320, 146); DrawString("\pSpace   drop");
    MoveTo(320, 164); DrawString("\pH       hold");
    MoveTo(320, 182); DrawString("\pP       pause");
    MoveTo(320, 200); DrawString("\pQ       quit");
    DrawBoard();
}

/* An update event: redraw our window in full, and clear any other
 * window's update region. Leaving another window's region set makes
 * the system send the same event again at once, forever -- a busy loop
 * that slowed the whole machine. */
static void HandleUpdate(EventRecord *e) {
    WindowPtr w = (WindowPtr)e->message;
    BeginUpdate(w);
    if (w == gWindow) DrawBoardFull();
    EndUpdate(w);
}

/* Menu bar, Cmd-keys, window drag and desk accessories, for every
 * event loop in the game. Returns 1 if the event was used. */
static int HandleMenuEvent(EventRecord *e) {
    WindowPtr w;
    short part;
    if (e->what == mouseDown) {
        part = FindWindow(e->where, &w);
        if (part == inMenuBar) handle_menu(MenuSelect(e->where));
        else if (part == inDrag) DragWindow(w, e->where, &qd.screenBits.bounds);
        else if (part == inSysWindow) SystemClick(e, w);
        else if (part == inContent && w != FrontWindow()) SelectWindow(w);
        return 1;
    }
    if ((e->what == keyDown || e->what == autoKey) && (e->modifiers & cmdKey)) {
        handle_menu(MenuKey((char)(e->message & charCodeMask)));
        return 1;
    }
    return 0;
}

/* ==================== Game Loop ==================== */

void HandleKey(char c) {
    c = (char)tolower((unsigned char)c);

    switch (c) {
        case 'j':  /* move left */
            if (fits_in(curshape, pos - 1))
                pos -= 1;
            break;

        case 'l':  /* move right */
            if (fits_in(curshape, pos + 1))
                pos += 1;
            break;

        case 'k': {  /* rotate: shapes[].rot chains to the next
                      * orientation of the same piece */
            const struct shape *rotated = &shapes[curshape->rot];
            if (fits_in(rotated, pos))
                curshape = rotated;
            break;
        }

        case ' ':  /* hard drop */
            while (fits_in(curshape, pos + B_COLS))
                pos += B_COLS;
            place(curshape, pos, 1);
            score += 2;
            elide();
            switched = 0;
            curshape = nextshape;
            nextshape = randshape();
            pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
            if (!fits_in(curshape, pos))
                gDone = true;
            gLastTick = TickCount();
            break;

        case 'h':  /* hold */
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
                if (!fits_in(curshape, pos))
                    gDone = true;
            }
            break;

        case 'p':  /* pause: wait for any further key before resuming */
            {
                EventRecord e;
                for (;;) {
                    if (WaitNextEvent(everyEvent, &e, 30, NULL)) {
                        if (HandleMenuEvent(&e))
                            continue;
                        if (e.what == keyDown || e.what == autoKey)
                            break;
                        if (e.what == updateEvt) {
                            HandleUpdate(&e);
                        }
                    }
                }
            }
            break;

        case 'q':
            gDone = true;
            break;

        default:
            return;  /* unrecognized key: no redraw needed */
    }

    DrawBoard();
}

void GameMainLoop(void) {
        dlog_write_chk(debugOn,"GameMainLoop %s", MAC_ARCH_STR);
    setup_board();
    srand(TickCount());
    curshape = randshape();
    nextshape = randshape();
    pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
    gLastTick = TickCount();
    DrawBoardFull();

    while (!gDone) {
        /* A single WaitNextEvent per iteration -- calling mac_yield()
         * here as well as GetNextEvent() below would mean two
         * separate calls competing for the same OS event queue.
         * mac_yield() has no way to hand a keystroke it consumed but
         * didn't act on (e.g. a plain 'j' with no cmdKey) back to
         * this loop, so most keypresses were being silently
         * swallowed before HandleKey() ever saw them. */
        /* Sleep until the next drop is due instead of a 1-tick poll, so
         * the rest of the system gets the time. */
        EventRecord event;
        long wait = (60L - gLevel * 6) - (TickCount() - gLastTick);
        if (wait < 1) wait = 1;
        if (WaitNextEvent(everyEvent, &event, wait, NULL)) {
            if (HandleMenuEvent(&event))
                ;
            else switch (event.what) {
                case keyDown: case autoKey:
                    HandleKey((char)(event.message & charCodeMask));
                    break;
                case updateEvt:
                    HandleUpdate(&event);
                    break;
            }
        }

        long now = TickCount();
        if (now - gLastTick > (60L - gLevel * 6)) {
            gLastTick = now;
            /* drop logic, collision, etc. — same as previous version */
            if (fits_in(curshape, pos + B_COLS)) {
                pos += B_COLS;
            } else {
                place(curshape, pos, 1);
                score++;
                elide();
                switched = 0;
                curshape = nextshape;
                nextshape = randshape();
                pos = A_FIRST * B_COLS + (B_COLS / 2) - 1;
                if (!fits_in(curshape, pos)) { gDone = true; break; }
            }
            DrawBoard();
        }
    }
}

int main(void) {
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("Tetris");
#ifdef MAC_PORT
    MaxApplZone();
    bt_mark("MaxApplZone");
#endif
    /* Config file decides whether debug logging is on; if the file
     * doesn't exist yet (first run), this creates it with the
     * compiled-in default so it's there to edit afterward. */
    config_select(configFile);
    debugOn = config_get_int("debug", debugOn);
    config_set_int("debug", debugOn);
    bt_mark("config read");

    switch (debugOn) {
        case 1:
            selectLog(debuggingLog, 1);
            dlog_write_chk(debugOn,"tetris starting on %s", MAC_ARCH_STR);
            break;
    }
#ifdef MAC_PORT
    mac_init_toolbox();
    bt_mark("toolbox up");
    dlog_write_chk(debugOn,"main after-mac_init_toolbox %s", MAC_ARCH_STR);
    setup_menus();
    bt_mark("menus up");
    dlog_write_chk(debugOn,"main after-setup_menus %s", MAC_ARCH_STR);
#endif

    SetRect(&gBoardRect, 60, 60, 60 + B_COLS*18, 60 + 20*18);
    dlog_write_chk(debugOn,"main after-SetRect-gBoardRect %s", MAC_ARCH_STR);
    Rect winRect;
    SetRect(&winRect, 40, 40, 520, 500);  /* 480x460 -- board + score + help fit comfortably without covering the whole screen */
    dlog_write_chk(debugOn,"main after-SetRect-winRect %s", MAC_ARCH_STR);
    gWindow = NewWindow(NULL, &winRect, "\pTetris", true,
                         documentProc, (WindowPtr)-1L, true, 0);
    dlog_write_chk(debugOn,"main after-NewWindow %s", MAC_ARCH_STR);
    SetPort(gWindow);
    dlog_write_chk(debugOn,"main after-SetPort %s", MAC_ARCH_STR);
    TextFont(systemFont); TextSize(12);
    dlog_write_chk(debugOn,"main after-TextFont-TextSize %s", MAC_ARCH_STR);

    for (;;) {
        gDone = false; score = 0;
        GameMainLoop();

#ifdef MAC_PORT
        /* Ask inside our own game window rather than via stdio.
         * printf/getchar() would go through RetroConsole's separate
         * console window, which doesn't automatically gain keyboard
         * focus just because we're now blocked on stdin -- the game
         * would sit there until the user happened to notice and
         * switch windows manually. Staying in the same window/event
         * loop that already handles input reliably avoids that. */
        SetPort(gWindow);
        MoveTo(20, 60);
        DrawString("\pPlay again? (Y/N)");
        {
            EventRecord e;
            char answer = 0;
            while (!answer) {
                if (WaitNextEvent(everyEvent, &e, 30, NULL)) {
                    if (HandleMenuEvent(&e)) {
                        /* Quit exits from handle_menu */
                    } else if (e.what == keyDown || e.what == autoKey) {
                        char k = (char)tolower((unsigned char)(e.message & charCodeMask));
                        if (k == 'y' || k == 'n')
                            answer = k;
                    } else if (e.what == updateEvt) {
                        HandleUpdate(&e);
                        MoveTo(20, 60);
                        DrawString("\pPlay again? (Y/N)");
                    }
                }
            }
            if (answer == 'n') {
                dlog_write_chk(debugOn,"you didnt want to play again\n");
                break;
            }
        }
#else
        printf("\nPlay again? (y/n) ");
        char c = (char)getchar();
        if (c == 'n' || c == 'N') {
            dlog_write_chk(debugOn,"you didnt want to play again\n");
            break;
        }
#endif
    }

    dlog_write_chk(debugOn,"tetris closing on %s", MAC_ARCH_STR);


#ifdef MAC_PORT
    ExitToShell();
#endif
    return 0;
}
