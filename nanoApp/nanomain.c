/*
 * nanomain.c -- the Macintosh entry point for nano.
 *
 * NO PATCH TO NANO. nano.c is compiled with -Dmain=nano_main, so its
 * main() becomes an ordinary function and this file supplies the real
 * one. That keeps the count of modified nano lines at ZERO, which
 * matters: every changed line is one to reapply at nano's next
 * release, and a rename on the compiler command line is not a change
 * to the source at all.
 *
 * What this does that a Unix main does not have to:
 *   - create the window and hand it to the screen layer, because
 *     there is no terminal to inherit
 *   - build argv from the documents the Finder passed, because a
 *     double-clicked application receives none
 */

#include "boottrace.h"
#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Fonts.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>
#include <Memory.h>
#include <SegLoad.h>       /* ExitToShell, for the Force Quit item */

#include "macscreen.h"
#include "mactrace.h"
#include "maclaunch.h"
#include "bindings.h"
#include "opendlg.h"
#include "shellfs.h"   /* SH_PATH_MAX */

#include <string.h>

/* nano's own main, renamed by the build. */
int nano_main(int argc, char **argv);

#define WIN_MARGIN   4
#define WIN_TITLEBAR 20
#define WIN_MENUBAR  20

/* ---- menus ---------------------------------------------------------
 *
 * Every command item works by INJECTING the control chord nano already
 * binds, so nano needs no menu support and no patch. The editor cannot
 * tell a menu selection from a keystroke, which is exactly the point:
 * the port keeps its zero-modified-lines property.
 *
 * The chords are nano's CLASSIC bindings, read out of its global.c
 * rather than remembered -- ^O is Write Out, ^R is Insert File, ^W is
 * Search, ^\ is Replace, ^K is Cut, ^U is Paste, ^_ is Go to Line.
 * (nano also has a "modern" set where ^O opens and ^W saves; it is
 * selected by --modernbindings, which this port does not pass.)
 */

#define MENU_APPLE  128
#define MENU_FILE   129
#define MENU_EDIT   130
#define MENU_SEARCH 131
#define MENU_KEYS   132

#define CTL(c)  ((c) - 'A' + 1)     /* ^A is 1 ... ^Z is 26 */
#define K_ESC   0x1B
#define K_CTL_BACKSLASH 0x1C        /* ^\ -- Replace */
#define K_CTL_UNDERSCORE 0x1F       /* ^_ -- Go to Line */

static MenuHandle gKeysMenu;

/* argv entries must outlive the call, so the handed-off path lives
 * here rather than on main's stack. */
static char gHandoff[SH_PATH_MAX + 1];

/* The Keys menu shows the live mask rather than a remembered copy, so
 * it cannot drift out of step with what the screen layer is doing. */
static void SyncKeysMenu(void) {
    int m;
    if (!gKeysMenu) return;
    m = scr_get_ctlmods();
    CheckItem(gKeysMenu, 1, (m & SCR_CTLMOD_OPTION)  != 0);
    CheckItem(gKeysMenu, 2, (m & SCR_CTLMOD_COMMAND) != 0);
    CheckItem(gKeysMenu, 3, (m & SCR_CTLMOD_CONTROL) != 0);
}

/* The binding-mode pair is a radio group, so the check marks follow
 * the mode rather than being toggled independently. */
static void SyncBindingsMenu(void) {
    if (!gKeysMenu) return;
    CheckItem(gKeysMenu, 7, bind_mode() == BIND_NANO);
    CheckItem(gKeysMenu, 8, bind_mode() == BIND_MAC);
    CheckItem(gKeysMenu, 10, bind_mac_eol() != 0);
}

/* Switching relabels the menus and rewrites nano's own bottom key bar.
 * bind_set_mode repaints that bar itself; nothing is injected, because
 * every chord that would force a redraw has a side effect of its own. */
static void SetBindings(int mode) {
    if (mode == bind_mode()) return;
    bind_set_mode(mode);
    SyncBindingsMenu();
}

static void ToggleCtlMod(int bit) {
    int m = scr_get_ctlmods() ^ bit;
    /* Never leave every stand-in off: on a machine with no Control key
     * that would make the editor unreachable from the keyboard
     * entirely, with no way back except the mouse. Refusing the last
     * one is kinder than honouring a request that strands the user. */
    if (m == 0) m = bit;
    scr_set_ctlmods(m);
    SyncKeysMenu();
}

static void ShowAbout(void) {
    DialogPtr d;
    short item;

    /* Fills the "^0" in DITL 128. The architecture is decided HERE,
     * where TARGET_CPU_PPC is genuinely defined -- Rez never receives
     * it, so an #ifdef in nano.r would always pick the 68k branch. The
     * note on that DITL item has the details. */
#ifdef TARGET_CPU_PPC
    ParamText("\pPowerPC (CFM)", "\p", "\p", "\p");
#else
    ParamText("\p68k", "\p", "\p", "\p");
#endif

    d = GetNewDialog(128, NULL, (WindowPtr)-1L);
    if (!d) return;
    ModalDialog(NULL, &item);
    DisposeDialog(d);
    /* The dialog covered the text; ask for a full repaint. */
    scr_invalidate();
    scr_refresh();
}

/* THE ESCAPE HATCH.
 *
 * Everything else in this file assumes nano is listening. This is what
 * exists for when it is not: it does not inject a chord, does not ask
 * nano to do anything, and does not depend on the keyboard working at
 * all. Two mouse clicks leave the application.
 *
 * That matters more here than in an ordinary Mac program. If the
 * Control stand-in is misconfigured -- or a machine turns up whose
 * keyboard this port has guessed wrong about -- then "Quit" below,
 * which politely asks nano to run its own exit, reaches an editor that
 * cannot hear it. Without this item the only way out would be to
 * restart the Macintosh.
 *
 * It is a CautionAlert and it says what it costs, because unlike
 * nano's own ^X this cannot stop to save the buffer. */
static void ForceQuit(void) {
    /* Item 2, not 1. Item 1 is Cancel and is the default button, so a
     * stray Return cancels rather than discarding the buffer -- see
     * the note on ALRT 129 in nano.r, which has to stay in step. */
    if (CautionAlert(129, NULL) == 2) {
        scr_close();
        ExitToShell();
    }
}

/* The Open item, by way of the Macintosh dialog rather than nano's own
 * text prompt.
 *
 * nano is told the answer the only way it listens: the chord that
 * raises its filename prompt, the pathname typed into it, and Return.
 * That is why the injection queue holds a whole string. ^R is nano's
 * Read File -- it inserts the chosen file at the cursor, which is what
 * nano means by opening a file while one is already loaded. */
static void OpenViaDialog(void) {
    char path[SH_PATH_MAX + 1];

    if (!open_dialog(path, (int)sizeof(path))) return;   /* cancelled */

    /* In typing order, which is the only order nano will accept. The
     * queue holds 320 and a path is at most SH_PATH_MAX, so the string
     * cannot fail to fit here -- but it is checked anyway, because the
     * alternative if it ever did would be nano left sitting at a
     * half-filled prompt with no Return coming. */
    scr_inject_key(CTL('R'));
    if (!scr_inject_string(path)) return;
    scr_inject_key('\r');
}

static void DoMenu(long sel) {
    /* Not HiWord/LoWord: this toolchain does not provide them, and the
     * arithmetic is clearer than the call would have been. */
    short mid = (short)((sel >> 16) & 0xFFFF);
    short mit = (short)(sel & 0xFFFF);

    switch (mid) {
    case MENU_APPLE:
        /* About is the only item. Desk accessories are deliberately
         * NOT listed: Retro68's interfaces provide no linkable
         * OpenDeskAcc -- macshellNative.c records the same finding and
         * defines it away to ((void)0) -- so appending 'DRVR' here
         * would fill the Apple menu with names that do nothing when
         * chosen. An absent feature beats a decorative one. */
        if (mit == 1) ShowAbout();
        break;

    /* Each item sends the chord its own Command letter names, so the
     * menu, the Command key and nano's bottom help bar cannot disagree
     * -- see the long note at the top of the menus in nano.r. */
    case MENU_FILE:
        if (mit == 1)      OpenViaDialog();            /* Read File  */
        else if (mit == 2) scr_inject_key(CTL('O'));   /* Write Out  */
        else if (mit == 3) scr_inject_key(CTL('S'));   /* Save       */
        else if (mit == 5) scr_inject_key(CTL('X'));   /* Exit -- nano
                                                        * prompts to save */
        else if (mit == 6) ForceQuit();                /* no questions */
        break;

    case MENU_EDIT:
        if (mit == 1)      scr_inject_key(CTL('K'));   /* Cut Text   */
        else if (mit == 2) scr_inject_key(CTL('U'));   /* Uncut Text */
        else if (mit == 4) scr_inject_key(CTL('J'));   /* Justify    */
        break;

    case MENU_SEARCH:
        if (mit == 1)      scr_inject_key(CTL('W'));   /* Where Is   */
        else if (mit == 2) {
            /* Where Is Next is M-W, and nano reads a Meta chord as ESC
             * followed by the letter -- which is why the injection
             * queue holds more than one key. */
            scr_inject_key(K_ESC);
            scr_inject_key('w');
        }
        else if (mit == 3) scr_inject_key(K_CTL_BACKSLASH);  /* ^\ */
        else if (mit == 5) scr_inject_key(K_CTL_UNDERSCORE); /* ^_ */
        break;

    case MENU_KEYS:
        if (mit == 1)      ToggleCtlMod(SCR_CTLMOD_OPTION);
        else if (mit == 2) ToggleCtlMod(SCR_CTLMOD_COMMAND);
        else if (mit == 3) ToggleCtlMod(SCR_CTLMOD_CONTROL);
        else if (mit == 5) scr_inject_key(CTL('G'));   /* nano's help */
        else if (mit == 7) SetBindings(BIND_NANO);
        else if (mit == 8) SetBindings(BIND_MAC);
        else if (mit == 10) {
            /* Takes effect on the NEXT read or write -- the buffer
             * already in memory has no line endings of its own, they
             * are made when it is saved. */
            bind_set_mac_eol(!bind_mac_eol());
            SyncBindingsMenu();
        }
        break;

    default:
        break;
    }
}

/* The idle hook, which fires when the screen layer is about to wait
 * for a key. That is the moment the editor is demonstrably alive -- it
 * has drawn itself and is asking for input -- so it is where the
 * startup trail is thrown away. See mactrace.h.
 *
 * Ordering: the trail is thrown away LAST. bind_apply_keybar() walks
 * nano's shortcut table and rewrites the strings in it, and of
 * everything on this pass that is the most likely thing to go wrong --
 * so it gets its own marker and the file survives until it returns.
 * Deleting the trail first would have turned a crash in there into no
 * report at all, which is the one outcome worth designing against. */
static void Idle(void) {
    mtrace("idle: relabelling nano's key bar");
    bind_apply_keybar();
    mtrace_done();
}

static void SetupMenus(void) {
    Handle mbar = GetNewMBar(128);
    if (!mbar) return;
    SetMenuBar(mbar);
    gKeysMenu = GetMenuHandle(MENU_KEYS);
    /* No AppendResMenu(..., 'DRVR') -- see the Apple case in DoMenu. */
    SyncKeysMenu();
    /* Names and Command letters throughout the bar come from the saved
     * binding mode, so the menus are correct before they are ever
     * drawn rather than being corrected afterwards. */
    bind_apply_menus();
    SyncBindingsMenu();
    DrawMenuBar();
    scr_set_menu_hook(DoMenu);

    /* nano builds its shortcut table after initscr(), so the key bar
     * cannot be relabelled from here -- the table does not exist yet.
     * The idle hook fires when the layer is about to wait for the
     * first key, by which time it does. bind_apply_keybar() is a
     * no-op unless something changed. */
    scr_set_idle_hook(Idle);

    /* The close box means "quit" to a Mac user, so route it to nano's
     * own exit chord. Left at its default it returned SCR_KEY_QUIT,
     * which nano has no binding for and quietly threw away -- the box
     * looked functional and did nothing. */
    scr_set_close_key(CTL('X'));
}

int main(void) {
    WindowPtr win;
    Rect r, screen;
    char *argv[8];
    int argc;
    short fontNum = 0;
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("Nano");
#ifdef MAC_PORT
#endif

    /* FIRST, before anything else can fail. See mactrace.h: if this
     * application bombs during startup, the file this creates is left
     * behind and its last line says how far it got. A run that reaches
     * the first keystroke deletes it. */
    mtrace_begin();
    mtrace("main entered");

    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    mtrace("toolbox initialised");

    /* AFTER the Toolbox, and before anything draws.
     *
     * The order matters in both directions. It has to come before the
     * menus are built, because the saved binding mode decides what
     * every menu item is called and which Command letter it answers
     * to. But it reads a file, and Retro68's malloc is NewPtr on the
     * application heap -- so running it ahead of MaxApplZone() meant
     * the first allocations of the program came out of the small
     * default zone, before the heap had been grown to the partition.
     * Doing file I/O before the Toolbox is initialised is the wrong
     * order whatever the machine, and this was the only thing in the
     * whole startup that did it. */
    bind_load();
    mtrace("bind_load: settings file read");

    /* Size the window to the screen, since an editor wants all of it.
     * Clamped the same way the shell's frontend clamps: menu bar,
     * title bar and a margin come off first. */
    screen = qd.screenBits.bounds;
    r.left   = WIN_MARGIN;
    r.top    = WIN_MENUBAR + WIN_TITLEBAR;
    r.right  = (short)(screen.right - screen.left - WIN_MARGIN);
    r.bottom = (short)(screen.bottom - screen.top - WIN_MARGIN);

    /* NewWindow, not NewCWindow: no Color QuickDraw on a 68000 Mac. */
    win = NewWindow(NULL, &r, "\pnano", true, documentProc,
                    (WindowPtr)-1L, false, 0);
    if (!win) return 1;
    SetPort(win);
    mtrace("window created");

    /* A monospaced font by NAME. Retro68's headers do not define the
     * old lowercase font constants, and GetFNum leaves 0 -- the system
     * font -- for a name it does not know, which is an acceptable
     * fallback. */
    GetFNum("\pMonaco", &fontNum);
    TextFont(fontNum);
    TextSize(9);

    mtrace("opening the screen layer");
    if (scr_open(win) != 0) return 1;

    /* After scr_open, so the hook is installed on a live screen -- a
     * menu selection can inject a key the moment the bar is drawn. */
    SetupMenus();
    mtrace("menus built");

    /* The Finder passes documents, not arguments. With none, nano
     * starts on an empty buffer exactly as `nano` with no operand
     * does. */
    argc = mac_launch_argv("nano", argv, 8);

    /* A launch from macshell carries its file here rather than in the
     * Finder's document list -- the shell LAUNCHES this application
     * rather than linking it, because nano is GPL-3.0 and linking
     * would oblige macshell to become GPL-3.0 too. See bindings.c.
     *
     * Only when the Finder passed nothing: a document dropped on the
     * icon is the more direct request and wins. */
    if (argc == 1 && bind_take_handoff(gHandoff, (int)sizeof(gHandoff)))
        argv[argc++] = gHandoff;

    mtrace("entering nano_main");
    {
        int rc = nano_main(argc, argv);
        scr_close();
        return rc;
    }
}
