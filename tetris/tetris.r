#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "Tetris Classic"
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

resource 'MBAR' (128) { { 128, 129 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Tetris\311", noicon, nokey, nomark, plain;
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

resource 'DLOG' (128) {
    {80, 80, 230, 420}, dBoxProc, visible, noGoAway, 0, 128, "About Tetris", centerMainScreen
};

resource 'DITL' (128) {
    {
        {130, 140, 150, 220}, Button { enabled, "OK" };
        {10, 10, 30, 340}, StaticText { disabled, "Tetris Classic" };
        {45, 10, 65, 340}, StaticText { disabled, "BSD Games Mac Port" };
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

