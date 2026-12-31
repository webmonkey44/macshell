/*
 * adventure.r -- Mac OS resources for Adventure (Colossal Cave)
 * Dual-architecture: 68k and PowerPC (CFM)
 */

#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "Adventure 1.0, BSD Games Mac Port (68k/PPC)"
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
    /* Sized for the LARGEST loadable campaign, not just the built-in
     * one. Long 751 costs ~220K when loaded (191K of text plus ~33K of
     * parsed tables), on top of the ~62K built-in world -- roughly
     * 280K of data before any code. The minimum has to cover the worst
     * case or selecting Long 751 fails at run time. */
    1280 * 1024,
    768  * 1024
};
#endif

#ifdef TARGET_CPU_PPC
#include "CodeFragments.r"
resource 'cfrg' (0) {
    {
        kPowerPC, kFullLib, kNoVersionNum, kNoVersionNum,
        kDefaultStackSize, kNoAppSubFolder,
        kApplicationCFrag, kIsCompleteCFrag, kNoPad,
        "Adventure"
    }
};
#endif

resource 'MBAR' (128) { { 128, 129, 132 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Adventure\311", noicon, nokey, nomark, plain;
        "-",                   noicon, nokey, nomark, plain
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

resource 'DLOG' (128, "About") {
    { 80, 80, 270, 432 },
    dBoxProc, visible, noGoAway, 0, 128, "About Adventure", centerMainScreen
};

resource 'DITL' (128) {
    {
        { 155, 140, 175, 220 },
        Button { enabled, "OK" };

        { 10, 10, 30, 340 },
        StaticText { disabled, "Adventure \xd0 Colossal Cave" };

        { 45, 10, 65, 340 },
        StaticText { disabled, "BSD Games Classic Mac Port" };

        { 80, 10, 140, 340 },
        StaticText { disabled,
            "The original text adventure by\n"
            "Crowther & Woods (1977).\n"
            "Seek treasure in the cave!" };

#ifdef TARGET_CPU_PPC
        { 145, 10, 160, 340 },
        StaticText { disabled, "PowerPC native build" }
#else
        { 145, 10, 160, 340 },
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
