#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "SpiRHunt Native"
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
    640 * 1024,
    384 * 1024
};

resource 'MBAR' (128) { { 128, 129, 130 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About SpiRHunt Native\311", noicon, nokey, nomark, plain;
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
 * at item 6) to "Fit to Screen". */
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
    {80, 80, 230, 420}, dBoxProc, visible, noGoAway, 0, 128, "About SpiRHunt Native", centerMainScreen
};

resource 'DITL' (128) {
    {
        {130, 140, 150, 220}, Button { enabled, "OK" };
        {10, 10, 30, 340}, StaticText { disabled, "SpiRHunt Native" };
        {45, 10, 65, 340}, StaticText { disabled, "BSD Trek -- pure QuickDraw/TextEdit, no console" };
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
