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
 * wump.c -- Hunt the Wumpus, Classic Mac OS console port via Retro68.
 *
 * This is now a thin frontend. All cave/movement/shooting logic lives
 * in shared/libwumpcore -- see wump_core.h. This file only handles
 * Mac Toolbox init/menus, implementing wu_puts()/wu_printf() via
 * stdio (this build is CONSOLE-linked via RetroConsole), and the
 * top-level main loop that reads a line via fgets() and hands it to
 * the library.
 *
 * wumpNative/ links the exact same core library and implements those
 * same two output functions differently (a native TextEdit view
 * instead of stdio) -- a bug fixed in the library is fixed for both
 * builds at once.
 */

#ifdef MAC_PORT
#include "boottrace.h"
#include "consolemenu.h"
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

#include "wump_core.h"

/* ---- Output abstraction: stdio, via RetroConsole's console window ---- */
void wu_puts(const char *s) { puts(s); }
void wu_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static const char debuggingLog[] = "wump.log";
static const char configFile[] = "wump.ini";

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

#ifdef MAC_PORT
static MenuHandle gAppleMenu, gGameMenu;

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

static void show_about_box(void) {
    dlog_write_chk(debugOn, "show_about_box %s", MAC_ARCH_STR);
    DialogPtr dlg = GetNewDialog(128, NULL, (WindowPtr)-1L);
    short item;
    if (!dlg) return;
    ModalDialog(NULL, &item);
    DisposeDialog(dlg);
}

static void setup_menus(void) {
    dlog_write_chk(debugOn, "setup_menus %s", MAC_ARCH_STR);
    Handle mbar = GetNewMBar(128);
    SetMenuBar(mbar);
    gAppleMenu = GetMenuHandle(128);
    AppendResMenu(gAppleMenu, 'DRVR');
    gGameMenu  = GetMenuHandle(129);
    DrawMenuBar();
}

static int gWantNewGame = 0;

static void handle_menu(long menu_choice) {
    dlog_write_chk(debugOn, "handle_menu %s", MAC_ARCH_STR);
    short menu_id   = HiWord(menu_choice);
    short menu_item = LoWord(menu_choice);

    switch (menu_id) {
        case 128: /* Apple */
            if (menu_item == 1) {
                show_about_box();
            } else {
                Str255 da_name;
                GetMenuItemText(gAppleMenu, menu_item, da_name);
                OpenDeskAcc(da_name);
            }
            break;
        case 129: /* Game */
            if (menu_item == 1) { /* New Game */
                gWantNewGame = 1;
                game_over = 1;
            } else if (menu_item == 3) { /* Quit */
                ExitToShell();
            }
            break;
    }
    HiliteMenu(0);
}

static void mac_yield(void) {
    /* Mouse-downs only: typed keys and the console window's update events
     * belong to the console. Taking every event here lost keys typed
     * during output and left the console window unredrawn. While the
     * console waits for input, menus go through console_menus_install(). */
    EventRecord evt;
    SystemTask();
    if (WaitNextEvent(mDownMask, &evt, 0, NULL)) {
        WindowPtr w;
        short part = FindWindow(evt.where, &w);
        switch (evt.what) {
            case mouseDown:
                if (part == inMenuBar) handle_menu(MenuSelect(evt.where));
                else if (part == inDrag) DragWindow(w, evt.where, &qd.screenBits.bounds);
                else if (part == inSysWindow) SystemClick(&evt, w);
                break;
            case keyDown:
            case autoKey:
                if (evt.modifiers & cmdKey)
                    handle_menu(MenuKey((char)(evt.message & charCodeMask)));
                break;
            case updateEvt:
                BeginUpdate(w);
                EndUpdate(w);
                break;
        }
    }
}
#else
static void mac_init_toolbox(void) {}
static void setup_menus(void) {}
static void mac_yield(void) {}
#endif /* MAC_PORT */

/* ------------------------------------------------------------------ */
/* Main game loop -- everything per-turn now delegates to the library  */
/* ------------------------------------------------------------------ */
static void play_game(void) {
    dlog_write_chk(debugOn, "play_game %s", MAC_ARCH_STR);
    char buf[64];

    wu_reset_world();

    while (!game_over) {
        mac_yield();

        printf("> ");
        fflush(stdout);
        if (!fgets(buf, sizeof(buf), stdin)) break;

        if (!wu_feed_line(buf)) break;
    }
}

/* ------------------------------------------------------------------ */
/* Entry point                                                         */
/* ------------------------------------------------------------------ */
int main(void) {
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("Wump");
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
            dlog_write_chk(debugOn, "Wump starting on %s", MAC_ARCH_STR);
            break;
    }

    mac_init_toolbox();
    bt_mark("toolbox up");
    setup_menus();
    bt_mark("menus up");
#ifdef MAC_PORT
    console_menus_install(handle_menu);
#endif

    for (;;) {
        play_game();

        printf("\nPlay again? (y/n) ");
        fflush(stdout);
        char buf[8];
        if (!fgets(buf, sizeof(buf), stdin) || (buf[0] & ~0x20) == 'N') {
            dlog_write_chk(debugOn, "you didnt want to play again\n");
            break;
        }
    }

    switch (debugOn) {
        case 1:
            dlog_write_chk(debugOn, "Wump closing on %s", MAC_ARCH_STR);
            break;
    }

#ifdef MAC_PORT
    ExitToShell();
#endif
    return 0;
}
