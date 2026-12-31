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
 * adventure.c -- Colossal Cave (Adventure), Classic Mac OS console port.
 *
 * This is now a thin frontend. All room/object/verb data and every
 * bit of gameplay logic (parsing, movement, puzzles, scoring, death
 * and respawn) live in shared/libadventurecore -- see
 * adventure_core.h. This file only handles:
 *
 *   - Mac Toolbox init/menus and the About/DebugAlert dialogs
 *   - implementing adv_puts()/adv_printf() via stdio, since this
 *     build is CONSOLE-linked (RetroConsole gives us a console window
 *     for free)
 *   - the top-level main loop: read a line via fgets(), hand it to
 *     the library, repeat
 *
 * adventureNative/ links the exact same core library and implements
 * those same two output functions differently (appending to a native
 * TextEdit view instead of stdio) -- a bug fixed in the library is
 * fixed for both builds at once.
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

#include "adventure_core.h"
#include "adventure_test.h"
#include "advent_campaign.h"
#include "advent_loader.h"

/* ---- Output abstraction: stdio, via RetroConsole's console window ---- */
void adv_puts(const char *s) {
    puts(s);
}

void adv_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static const char debuggingLog[] = "adventure.log";
static const char configFile[] = "adventure.ini";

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

/* ---- Mac Toolbox ---- */
#ifdef MAC_PORT
static MenuHandle gAppleMenu, gGameMenu;
static MenuHandle gCampaignMenu;
static MenuHandle gTestMenu;   /* NULL unless the "testing" marker file exists */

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
    if (!d) return;
    ModalDialog(NULL, &item);
    DisposeDialog(d);
}

static void UpdateCampaignCheckmarks(void);   /* defined below */

static void setup_menus(void) {
    dlog_write_chk(debugOn, "setup_menus %s", MAC_ARCH_STR);
    Handle mb = GetNewMBar(128);
    SetMenuBar(mb);
    gAppleMenu = GetMenuHandle(128);
    AppendResMenu(gAppleMenu, 'DRVR');
    gGameMenu  = GetMenuHandle(129);
    gCampaignMenu = GetMenuHandle(132);

    /* Hidden Test menu -- see adventureNative.c for the rationale. */
    if (adv_testing_enabled()) {
        dlog_write_chk(debugOn, "test menu enabled %s", MAC_ARCH_STR);
        gTestMenu = GetMenu(131);
        if (gTestMenu)
            InsertMenu(gTestMenu, 0);
    }

    DrawMenuBar();
    UpdateCampaignCheckmarks();
}


/* Marks the active campaign in the Campaign menu, the standard Mac
 * convention for a set of mutually exclusive choices. */
static void UpdateCampaignCheckmarks(void) {
    dlog_write_chk(debugOn, "UpdateCampaignCheckmarks %s", MAC_ARCH_STR);
    int i;
    if (!gCampaignMenu) return;
    for (i = 0; i < ADV_CAMPAIGN_COUNT; i++)
        CheckItem(gCampaignMenu, (short)(i + 1), false);
    CheckItem(gCampaignMenu, (short)(adv_campaign + 1), true);
}

static void handle_menu(long mc) {
    dlog_write_chk(debugOn, "handle_menu %s", MAC_ARCH_STR);
    short mid = HiWord(mc), mit = LoWord(mc);
    if (mid == 128) {
        if (mit == 1) show_about();
        else { Str255 n; GetMenuItemText(gAppleMenu, mit, n); OpenDeskAcc(n); }
    } else if (mid == 129) {
        if (mit == 1) game_over = 2;                       /* New Game */
        else if (mit == 3) {                               /* Save */
            adv_puts(adv_save_game("adventure.sav")
                     ? "Game saved." : "Could not save the game.");
        } else if (mit == 4) {                             /* Restore */
            if (adv_restore_game("adventure.sav")) {
                adv_puts("Game restored.");
                describe_room(1);
            } else adv_puts("No saved game found.");
        } else if (mit == 6) ExitToShell();
    } else if (mid == 131) {
        switch (mit) {
            case 1: adv_run_all_tests();        break;
            case 3: adv_run_canonical_tests();  break;
            case 4: adv_run_regression_tests(); break;
            case 5: adv_report_deviations();    break;
            case 7: adv_run_all_campaign_tests(); break;
            case 8: adv_validate_campaign(adv_campaign); break;
        }
    } else if (mid == 132) {                       /* Campaign menu */
        int which = mit - 1;
        if (which >= 0 && which < ADV_CAMPAIGN_COUNT && which != adv_campaign) {
            if (adv_set_campaign(which)) {
                UpdateCampaignCheckmarks();
                adv_printf("\nCampaign: %s\n", adv_campaign_name(which));
                describe_room(1);
            } else {
                /* file-backed campaigns need their data file beside the
                 * app; say so rather than failing silently */
                adv_printf("\nCould not start %s: %s\n",
                           adv_campaign_name(which),
                           adv_load_error() ? adv_load_error()
                                            : "campaign data unavailable");
            }
        }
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
    char buf[128];

    reset_world();

    adv_print_banner();
    if (fgets(buf, sizeof(buf), stdin) && (buf[0] == 'y' || buf[0] == 'Y')) {
        adv_print_instructions();
    }

    describe_room(1);

    while (!game_over) {
        mac_yield();
        adv_begin_turn();

        printf("\n> ");
        fflush(stdout);
        if (!fgets(buf, sizeof(buf), stdin)) break;

        if (!adv_process_line(buf)) break;
    }

    adv_print_game_over_summary();
}

/* ------------------------------------------------------------------ */
/* Entry point                                                         */
/* ------------------------------------------------------------------ */
int main(void) {
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("Adventure");
#ifdef MAC_PORT
    MaxApplZone();
    bt_mark("MaxApplZone");
#endif
    /* Config file decides whether debug logging is on; if the file
     * doesn't exist yet (first run), this creates it with the
     * compiled-in default (debugOn's initializer in adventure_core.c)
     * so it's there to edit afterward. */
    config_select(configFile);
    debugOn = config_get_int("debug", debugOn);
    config_set_int("debug", debugOn);
    bt_mark("config read");

    switch (debugOn) {
        case 1:
            selectLog(debuggingLog, 1);
            dlog_write_chk(debugOn, "adventure starting on %s", MAC_ARCH_STR);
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
            dlog_write_chk(debugOn, "adventure closing on %s", MAC_ARCH_STR);
            break;
    }

#ifdef MAC_PORT
    ExitToShell();
#endif
    return 0;
}
