#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "Adventure Native"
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
    /* Preferred / minimum partition. The transcript widget's line
     * buffer (libnativeui: TV_MAX_LINES * TV_MAX_LINE_LEN = ~50K)
     * is the largest single contributor. Raise BOTH of these if
     * you raise those tunables. */
    /* Sized for the LARGEST loadable campaign, not just the built-in
     * one. Long 751 costs ~220K when loaded (191K of text plus ~33K of
     * parsed tables), on top of the ~62K built-in world and the ~50K
     * transcript buffer -- roughly 330K of data before any code. The
     * smaller campaigns need far less, but the partition has to cover
     * the worst case or selecting Long 751 fails at run time. */
    1280 * 1024,
    768 * 1024
};

resource 'MBAR' (128) { { 128, 129, 130, 132 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Adventure Native\311", noicon, nokey, nomark, plain;
        "-", noicon, nokey, nomark, plain;
    }
};

resource 'MENU' (129, "Game") {
    129, textMenuProc, allEnabled, enabled, "Game",
    {
        "New Game",     noicon, "N", nomark, plain;
        "-",            noicon, nokey, nomark, plain;
        "Save Game",    noicon, "S", nomark, plain;
        "Restore Game", noicon, "R", nomark, plain;
        "-",            noicon, nokey, nomark, plain;
        "Quit",         noicon, "Q", nomark, plain
    }
};

/* Campaign menu. Item N selects campaign N-1; a checkmark marks the
 * active one. Keeping campaigns in their own menu avoids the fragile
 * item-numbering that comes of appending them to Game -- an earlier
 * revision did exactly that and silently shifted Quit out from under
 * its handler. */
resource 'MENU' (132, "Campaign") {
    132, textMenuProc, allEnabled, enabled, "Campaign",
    {
        "Woods 350-point (built in)",  noicon, nokey, nomark, plain;
        "Woods 350 (NetBSD revision)", noicon, nokey, nomark, plain;
        "Woods 430-point",             noicon, nokey, nomark, plain;
        "McDonald 551-point",          noicon, nokey, nomark, plain;
        "Long 751-point",              noicon, nokey, nomark, plain
    }
};

/* Item numbers matter here: handle_menu() maps items 1-5 directly to
 * kProfiles[0..4] (Tiny..Huge), and item 7 (after the "-" separator
 * at item 6) to "Fit to Screen". If you add/remove/reorder items,
 * update NUM_PROFILES-based math in adventureNative.c's handle_menu(). */
resource 'MENU' (130, "View") {
    130, textMenuProc, 0x7FFFFFFF, enabled, "View",
    {
        "Tiny", noicon, nokey, nomark, plain;
        "Small", noicon, nokey, nomark, plain;
        "Medium", noicon, nokey, nomark, plain;
        "Large", noicon, nokey, nomark, plain;
        "Huge", noicon, nokey, nomark, plain;
        "-", noicon, nokey, nomark, plain;
        "Fit to Screen", noicon, "F", nomark, plain;
    }
};

/* Hidden Test menu. Deliberately NOT listed in the 'MBAR' above --
 * adventure*.c calls GetMenu(131)+InsertMenu() at startup only when a
 * file named "testing" sits beside the app. */
resource 'MENU' (131, "Test") {
    131, textMenuProc, allEnabled, enabled, "Test",
    {
        "Run All Tests", noicon, nokey, nomark, plain;
        "-", noicon, nokey, nomark, plain;
        "Canonical Only", noicon, nokey, nomark, plain;
        "Regression Only", noicon, nokey, nomark, plain;
        "Report Deviations", noicon, nokey, nomark, plain;
        "-", noicon, nokey, nomark, plain;
        "Validate All Campaigns", noicon, nokey, nomark, plain;
        "Validate This Campaign", noicon, nokey, nomark, plain;
    }
};

resource 'DLOG' (128) {
    {80, 80, 230, 420}, dBoxProc, visible, noGoAway, 0, 128, "About Adventure Native", centerMainScreen
};

resource 'DITL' (128) {
    {
        {130, 140, 150, 220}, Button { enabled, "OK" };
        {10, 10, 30, 340}, StaticText { disabled, "Adventure Native" };
        {45, 10, 65, 340}, StaticText { disabled, "Colossal Cave -- pure QuickDraw/TextEdit, no console" };
        {90, 10, 110, 340}, StaticText { disabled, "Shares core gameplay logic with the console build" };
    }
};

resource 'DLOG' (129, "Debug") {
    {80,80,180,360},
    dBoxProc,
    visible,
    noGoAway,
    0,
    129,
    "Debug",
    centerMainScreen
};

resource 'DITL' (129) {
{
    {70,120,90,180},
    Button { enabled, "OK" };

    {15,15,55,250},
    StaticText { disabled, "^0" };
}
};
