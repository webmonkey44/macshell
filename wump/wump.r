/*
 * wump.r -- Mac OS resources for Wump (Hunt the Wumpus)
 * Dual-architecture: 68k and PowerPC (CFM)
 */

#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "Wump 1.0, BSD Games Mac Port (68k/PPC)"
};

/*
 * SIZE resource.
 * PPC builds need more headroom for CFM/runtime overhead.
 * (We use a script-level #ifdef fed from CMake via -DTARGET_CPU_PPC.
 * Rez doesn't understand C preprocessor, so we ship two variants
 * and select via the Rez -d flag set in CMakeLists.txt.
 */

#ifdef TARGET_CPU_PPC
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
    reserved, reserved, reserved,
    1536 * 1024,
    768  * 1024
};
#else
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
    reserved, reserved, reserved,
    512 * 1024,
    256 * 1024
};
#endif

/* CFM code fragment descriptor - required for PPC apps */
#ifdef TARGET_CPU_PPC
#include "CodeFragments.r"
resource 'cfrg' (0) {
    {
        kPowerPC,
        kFullLib,
        kNoVersionNum,
        kNoVersionNum,
        kDefaultStackSize,
        kNoAppSubFolder,
        kApplicationCFrag,
        kIsCompleteCFrag,
        kNoPad,
        "Wump"
    }
};
#endif

resource 'MBAR' (128) { { 128, 129 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Wump\311", noicon, nokey, nomark, plain;
        "-",              noicon, nokey, nomark, plain
    }
};

resource 'MENU' (129, "Game") {
    129, textMenuProc, allEnabled, enabled, "Game",
    {
        "New Game", noicon, "N", nomark, plain;
        "-",        noicon, nokey, nomark, plain;
        "Quit",     noicon, "Q", nomark, plain
    }
};

resource 'DLOG' (128, "About") {
    { 80, 100, 230, 420 },
    dBoxProc, visible, noGoAway, 0, 128, "About Wump", centerMainScreen
};

resource 'DITL' (128) {
    {
        { 120, 130, 140, 210 },
        Button { enabled, "OK" };

        { 10, 10, 30, 300 },
        StaticText { disabled, "Wump \xd0 Hunt the Wumpus" };

        { 45, 10, 65, 300 },
        StaticText { disabled, "BSD Games Classic Mac Port" };

        { 80, 10, 100, 300 },
        StaticText { disabled, "Original game (1973), BSD version" };

#ifdef TARGET_CPU_PPC
        { 105, 10, 120, 300 },
        StaticText { disabled, "PowerPC native build" }
#else
        { 105, 10, 120, 300 },
        StaticText { disabled, "68k build" }
#endif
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
