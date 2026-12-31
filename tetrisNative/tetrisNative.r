#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "Tetris Native"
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
    512 * 1024,
    256 * 1024
};

resource 'MBAR' (128) { { 128, 129, 130 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Tetris Native\311", noicon, nokey, nomark, plain;
        "-", noicon, nokey, nomark, plain;
    }
};

resource 'MENU' (129, "Game") {
    129, textMenuProc, allEnabled, enabled, "Game",
    {
        "New Game", noicon, "N", nomark, plain;
        "-", noicon, nokey, nomark, plain;
        "Quit", noicon, "Q", nomark, plain;
    }
};

/* Item numbers matter here: handle_menu() maps items 1-5 directly to
 * kProfiles[0..4] (Tiny..Huge), and item 7 (after the "-" separator
 * at item 6) to "Fit to Screen". If you add/remove/reorder items,
 * update NUM_PROFILES-based math in tetrisNative.c's handle_menu(). */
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

resource 'DLOG' (128) {
    {80, 80, 230, 420}, dBoxProc, visible, noGoAway, 0, 128, "About Tetris Native", centerMainScreen
};

resource 'DITL' (128) {
    {
        {130, 140, 150, 220}, Button { enabled, "OK" };
        {10, 10, 30, 340}, StaticText { disabled, "Tetris Native" };
        {45, 10, 65, 340}, StaticText { disabled, "BSD Games Mac Port -- pure QuickDraw, no console" };
        {90, 10, 110, 340}, StaticText { disabled, "68k build" };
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

/* Native "play again?" prompt -- item 1 is Yes, item 2 is No. Used
 * instead of a stdio prompt so there's never a second, separately
 * focused window involved in answering it. */
resource 'DLOG' (130, "Play Again") {
    {100, 100, 220, 400}, dBoxProc, visible, noGoAway, 0, 130, "Game Over", centerMainScreen
};

resource 'DITL' (130) {
    {
        {80, 210, 100, 280}, Button { enabled, "Yes" };
        {80, 120, 100, 190}, Button { enabled, "No" };
        {10, 10, 55, 290}, StaticText { disabled, "Game Over!  Play again?" };
    }
};
