/*
 * spirhunt.r -- Mac OS resources for SpiRHunt (BSD Trek)
 * Dual-architecture: 68k and PowerPC (CFM)
 */

#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "SpiRHunt 1.0, BSD Games Mac Port (68k/PPC)"
};

#ifdef TARGET_CPU_PPC
resource 'SIZE' (-1) {
    dontSaveScreen, acceptSuspendResumeEvents, enableOptionSwitch,
    canBackground, multiFinderAware, backgroundAndForeground,
    dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible,
    notHighLevelEventAware, onlyLocalHLEvents, notStationeryAware,
    dontUseTextEditServices, reserved, reserved, reserved,
    2048 * 1024,
    1024 * 1024
};
#else
resource 'SIZE' (-1) {
    dontSaveScreen, acceptSuspendResumeEvents, enableOptionSwitch,
    canBackground, multiFinderAware, backgroundAndForeground,
    dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible,
    notHighLevelEventAware, onlyLocalHLEvents, notStationeryAware,
    dontUseTextEditServices, reserved, reserved, reserved,
    768 * 1024,
    512 * 1024
};
#endif

#ifdef TARGET_CPU_PPC
#include "CodeFragments.r"
resource 'cfrg' (0) {
    {
        kPowerPC, kFullLib, kNoVersionNum, kNoVersionNum,
        kDefaultStackSize, kNoAppSubFolder,
        kApplicationCFrag, kIsCompleteCFrag, kNoPad,
        "SpiRHunt"
    }
};
#endif

resource 'MBAR' (128) { { 128, 129 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About SpiRHunt\311", noicon, nokey, nomark, plain;
        "-",                  noicon, nokey, nomark, plain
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
    { 80, 80, 250, 432 },
    dBoxProc, visible, noGoAway, 0, 128, "About SpiRHunt", centerMainScreen
};

resource 'DITL' (128) {
    {
        { 140, 140, 160, 220 },
        Button { enabled, "OK" };

        { 10, 10, 30, 340 },
        StaticText { disabled, "SpiRHunt \xd0 BSD Star Trek Game" };

        { 45, 10, 65, 340 },
        StaticText { disabled, "BSD Games Classic Mac Port" };

        { 80, 10, 120, 340 },
        StaticText { disabled,
            "Hunt Klingons across the galaxy.\n"
            "Original trek (1976) by Eric Allman." };

#ifdef TARGET_CPU_PPC
        { 128, 10, 143, 340 },
        StaticText { disabled, "PowerPC native build" }
#else
        { 128, 10, 143, 340 },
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
