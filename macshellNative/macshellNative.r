/*
 * macshellNative.r -- resources for the windowed shell.
 *
 * Includes Types.r and MacTypes.r, NOT Retro68APPL.r. The latter is
 * for the console applications and does not define the MENU or MBAR
 * templates; using it here produced "Can't find type definition for
 * 'MBAR'". The game frontends use these two, and this file follows
 * their idioms deliberately -- they are the ones known to pass Rez.
 */

#include "Types.r"
#include "MacTypes.r"

resource 'vers' (1) {
    0x01, 0x00, release, 0x00,
    verUS,
    "1.0",
    "macshell (native)"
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
    /* NOT high-level-event aware, deliberately, and it is worth saying
     * why since passing a document to another application sounds like
     * it would need this.
     *
     * It does not. Documents are handed to the Process Manager as
     * LAUNCH PARAMETERS, which it delivers to the launched program --
     * our own awareness never enters into it. And claiming the bit
     * would be a lie with consequences: an application that declares
     * itself high-level-event aware is expected to answer 'oapp',
     * 'odoc', 'pdoc' and 'quit', and neither frontend installs a
     * handler for any of them. Ignoring 'quit' means the Finder cannot
     * shut the machine down cleanly. */
    notHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    /* The transcript widget's line buffer (~50K) and the shell's own
     * working pool (20K) are the largest contributors, on top of about
     * 29K of other static tables and the built-in manual. Kept modest
     * so the shell still runs on a 4 MB Macintosh Plus, which is the
     * machine this frontend exists for. */
    768 * 1024,
    512 * 1024
};

resource 'MBAR' (128) { { 128, 129, 130, 131, 132 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About macshell\311", noicon, nokey, nomark, plain;
        "-",                  noicon, nokey, nomark, plain;
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, allEnabled, enabled, "File",
    {
        "New Session", noicon, "N", nomark, plain;
        "-",           noicon, nokey, nomark, plain;
        "Quit",        noicon, "Q", nomark, plain
    }
};

/* Left empty on purpose: AppendResMenu(..., 'FONT') fills it from the
 * fonts actually installed on the machine at run time. */
resource 'MENU' (130, "Font") {
    130, textMenuProc, allEnabled, enabled, "Font",
    {
    }
};

resource 'MENU' (131, "View") {
    131, textMenuProc, allEnabled, enabled, "View",
    {
        "9 point",        noicon, nokey, nomark, plain;
        "10 point",       noicon, nokey, nomark, plain;
        "12 point",       noicon, nokey, nomark, plain;
        "14 point",       noicon, nokey, nomark, plain;
        "18 point",       noicon, nokey, nomark, plain;
        "-",              noicon, nokey, nomark, plain;
        "White on Black", noicon, nokey, nomark, plain;
        "-",              noicon, nokey, nomark, plain;
        /* Sets $PS1 back to the plain default. The coloured prompt
         * presets that used to sit here are gone: they read as theme
         * settings while "White on Black" above is the actual theme
         * ($SCREEN), and having both in one menu was the confusion
         * that made the two look like one setting. Coloured prompts
         * are still available from the shell -- `prompt` lists them
         * all, and there are more there than would ever fit here. */
        "Plain Prompt",   noicon, nokey, nomark, plain
    }
};

/* Window sizes. The item order must match kProfiles[] in
 * macshellNative.c, and "Fit to Screen" must sit at WIN_FIT_ITEM --
 * one past the profiles and the separator. */
resource 'MENU' (132, "Window") {
    132, textMenuProc, allEnabled, enabled, "Window",
    {
        "Small (512 x 342 screen)",  noicon, nokey, nomark, plain;
        "Medium (640 x 480 screen)", noicon, nokey, nomark, plain;
        "Large (800 x 600 screen)",  noicon, nokey, nomark, plain;
        "Huge (1024 x 768 screen)",  noicon, nokey, nomark, plain;
        "-",                         noicon, nokey, nomark, plain;
        "Fit to Screen",             noicon, "M", nomark, plain
    }
};
