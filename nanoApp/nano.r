/*
 * nano.r -- resources for nano.
 *
 * Types.r and MacTypes.r, not Retro68APPL.r: the latter does not
 * define the templates used here. Same lesson as macshellNative.r.
 */

#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "bsd2mac",
    "GNU nano (bsd2mac port)"
};

resource 'SIZE' (-1) {
    dontSaveScreen,
    acceptSuspendResumeEvents,
    enableOptionSwitch,
    canBackground,
    multiFinderAware,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    notHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    /* An editor holds the file being edited plus its undo history, on
     * top of the screen grid. More generous than the shell's, and
     * still modest enough for a 4 MB machine. */
    1024 * 1024,
    640 * 1024
};

/* ---- menus ---------------------------------------------------------
 *
 * nano is driven entirely by Control chords, and a Macintosh Plus
 * keyboard has no Control key -- see the long note in macscreen.h.
 * These menus are the answer that needs no keyboard at all: every item
 * INJECTS the chord it stands for, so nano itself is untouched and the
 * patch count stays at zero.
 *
 * CHOOSING THE COMMAND-KEY EQUIVALENTS
 *
 * Several Command chords are claimed by the system before an
 * application ever sees them, and putting a menu item on one produces
 * an item that silently does nothing. Deliberately avoided here:
 *
 *   Cmd-.                interrupt; trapped far below the event loop
 *   Cmd-Shift-1/2/0      eject floppy (FKEY)
 *   Cmd-Shift-3/4        screen capture (FKEY)
 *   Cmd-Option-Esc       Force Quit (System 7+)
 *   Cmd-Tab              application switcher (Mac OS 8.5+)
 *   Cmd-Space            keyboard layout switching
 *
 * What is used below is the ordinary Mac vocabulary -- O, S, Q, X, V,
 * F, R, L, J -- which no system version claims. The nano chord each
 * one sends is in the comment beside it, and they are nano's CLASSIC
 * bindings (global.c's `else` branch; the modern set needs
 * --modernbindings, which this port does not pass).
 */

resource 'MBAR' (128) { { 128, 129, 130, 131, 132 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About nano\311", noicon, nokey, nomark, plain;
        "-",              noicon, nokey, nomark, plain;
    }
};

/* THE COMMAND LETTER IS ALWAYS NANO'S OWN CHORD LETTER.
 *
 * An earlier version of these menus followed Macintosh convention --
 * Cmd-X for Cut, Cmd-R for Replace, Cmd-Q for Quit -- and it was
 * wrong here. nano's bottom two lines advertise ^X as Exit and ^R as
 * Read File, so the menu bar and the editor's own help bar disagreed
 * about what the same letter meant. Pressing Cmd-X cut a line while
 * the screen said it should exit.
 *
 * It stopped being merely confusing on an emulator: Mini vMac maps the
 * host Alt key onto Command, because that is where a Mac keyboard puts
 * it, so a user pressing what they think is Option lands on the
 * Command equivalents instead.
 *
 * So the rule is now: an item's Command letter is the SAME letter as
 * the nano chord it sends, and it carries nano's own name for the
 * command. Cmd-X, Option-X and Control-X all do ^X, which is Exit,
 * which is what the bottom bar says. There is nothing left to
 * conflict.
 *
 * Cmd-Q is deliberately NOT Quit. Quit is Cmd-X, because nano exits
 * with ^X. Following the Mac here would recreate the exact problem
 * this replaced. */

resource 'MENU' (129, "File") {
    129, textMenuProc, allEnabled, enabled, "File",
    {
        "Read File",    noicon, "R", nomark, plain;   /* ^R */
        "Write Out",    noicon, "O", nomark, plain;   /* ^O */
        "Save",         noicon, "S", nomark, plain;   /* ^S */
        "-",            noicon, nokey, nomark, plain;
        "Exit",         noicon, "X", nomark, plain;   /* ^X */
        /* Deliberately WITHOUT a Command equivalent. It is the escape
         * hatch for a keyboard that is not reaching nano, so a key
         * equivalent would be the one thing it cannot rely on -- and
         * leaving it off also means it cannot be hit by accident while
         * reaching for Exit. Mouse only, and it asks first. */
        "Force Quit\311", noicon, nokey, nomark, plain
    }
};

resource 'MENU' (130, "Edit") {
    130, textMenuProc, allEnabled, enabled, "Edit",
    {
        "Cut Text",     noicon, "K", nomark, plain;   /* ^K */
        "Uncut Text",   noicon, "U", nomark, plain;   /* ^U */
        "-",            noicon, nokey, nomark, plain;
        "Justify",      noicon, "J", nomark, plain    /* ^J */
    }
};

/* Replace and Go To Line have no Command equivalent because their nano
 * chords are ^\ and ^_ -- punctuation that a MENU key field cannot
 * carry. They stay reachable by mouse, and by the chord itself. */
resource 'MENU' (131, "Search") {
    131, textMenuProc, allEnabled, enabled, "Search",
    {
        "Where Is",       noicon, "W", nomark, plain; /* ^W  */
        "Where Is Next",  noicon, nokey, nomark, plain;/* M-W */
        "Replace",        noicon, nokey, nomark, plain;/* ^\  */
        "-",              noicon, nokey, nomark, plain;
        "Go To Line",     noicon, nokey, nomark, plain /* ^_  */
    }
};

/* The point of this menu. Each of the first three toggles one modifier
 * as a stand-in for Control, and they are independent -- turning all
 * three on is a reasonable thing to want. Checkmarks are set at run
 * time from the mask, so the menu always shows the truth rather than a
 * guess made when it was built.
 *
 * "Command acts as Control" is OFF by default and carries a cost the
 * other two do not: while it is on, the Command equivalents above stop
 * reaching the menus, because the editor is taking those chords. The
 * menus still work with the mouse, which is why this is offered at all
 * rather than refused. */
resource 'MENU' (132, "Keys") {
    132, textMenuProc, allEnabled, enabled, "Keys",
    {
        "Option acts as Control",           noicon, nokey, nomark, plain;
        "Command acts as Control",          noicon, nokey, nomark, plain;
        "Control acts as Control",          noicon, nokey, nomark, plain;
        "-",                                noicon, nokey, nomark, plain;
        /* Item 5's name and key are rewritten at run time by
         * bind_apply_menus() -- "Get Help" with Cmd-G in nano mode,
         * "Help" with Cmd-/ in Macintosh mode. What is written here is
         * only the starting text. */
        "Get Help",                         noicon, "G", nomark, plain;
        "-",                                noicon, nokey, nomark, plain;
        /* Which keyboard vocabulary nano speaks. Checkmarked as a
         * radio pair at run time; the choice is saved in nano.ini. */
        "nano Key Bindings",                noicon, nokey, nomark, plain;
        "Macintosh Key Bindings",           noicon, nokey, nomark, plain;
        "-",                                noicon, nokey, nomark, plain;
        /* Checkmarked at run time; saved in nano.ini. OFF by default,
         * because guessing wrong about a file's line endings is worse
         * than leaving the file alone. */
        "Macintosh Line Endings (CR)",      noicon, nokey, nomark, plain
    }
};

resource 'DLOG' (128, "About") {
    { 70, 90, 250, 430 },
    dBoxProc, visible, noGoAway, 0, 128, "About nano", centerMainScreen
};

resource 'DITL' (128) {
    {
        { 150, 140, 170, 220 },
        Button { enabled, "OK" };

        { 10, 10, 30, 320 },
        StaticText { disabled, "GNU nano \xd0 bsd2mac port" };

        { 35, 10, 55, 320 },
        StaticText { disabled, "nano is free software under the GPL v3." };

        { 70, 10, 90, 320 },
        StaticText { disabled, "No Control key? Use Option or Command." };

        { 90, 10, 110, 320 },
        StaticText { disabled, "They send nano's own chords: X exits," };

        { 110, 10, 130, 320 },
        StaticText { disabled, "O writes out, W searches, K cuts." };

        /* "^0", filled by ParamText at run time -- NOT an
         * #ifdef TARGET_CPU_PPC block.
         *
         * The #ifdef idiom the other .r files use does not work and
         * never has. Retro68's add_application() opens with a bare
         * set(REZ_FLAGS), which clears whatever the caller put there,
         * and it exposes no argument for Rez defines -- so the
         * `set(REZ_FLAGS -d TARGET_CPU_PPC)` lines in wump, spirhunt
         * and the rest reach Rez as nothing at all and every
         * arch-conditional block silently takes its #else branch.
         * Verified by building for PowerPC and finding "68k" in the
         * resource fork.
         *
         * ParamText sidesteps it: the C compiler genuinely does get
         * TARGET_CPU_PPC, so the string is chosen where the define
         * actually exists. wump.r's Debug dialog already uses this
         * same "^0" idiom. */
        { 152, 20, 172, 200 },
        StaticText { disabled, "^0" }
    }
};

/* The Force Quit confirmation. A CautionAlert, not a NoteAlert: this
 * discards unsaved work, and the caution icon is the Mac's own way of
 * saying so before the user commits.
 *
 * Item 1 is Cancel and item 2 is Force Quit. Item 1 is the DEFAULT
 * button on the Mac -- the one a stray Return presses -- so the
 * harmless choice is the one that happens by accident. ForceQuit() in
 * nanomain.c therefore tests for item 2, and that pairing is load
 * bearing: swap these buttons without changing the test and Cancel
 * starts discarding the buffer. */
resource 'ALRT' (129, "Force Quit") {
    { 90, 100, 214, 440 },
    129,
    { OK, visible, silent,
      OK, visible, silent,
      OK, visible, silent,
      OK, visible, silent },
    centerMainScreen
};

resource 'DITL' (129) {
    {
        { 94, 250, 114, 320 },
        Button { enabled, "Cancel" };

        { 94, 150, 114, 240 },
        Button { enabled, "Force Quit" };

        { 10, 70, 30, 330 },
        StaticText { disabled, "Quit nano without saving?" };

        { 38, 70, 86, 330 },
        StaticText { disabled,
            "Any changes since the last save will be lost. "
            "To save first, cancel and choose Save." };
    }
};
