#include "Retro68APPL.r"
#include "Menus.r"

/* SIZE. Without this resource the application gets whatever default
 * the System hands out, which on a small machine is far less than the
 * shell needs -- the shared pool alone is 20K, and RetroConsole wants
 * its own buffers on top.
 *
 * The figures below are deliberately modest so the shell still runs on
 * a 4 MB Macintosh Plus: 512K preferred, 384K minimum. That is enough
 * for the 20K pool, the ~29K of remaining static tables, the built-in
 * manual, and headroom for the console. */
resource 'SIZE' (-1) {
    reserved,
    acceptSuspendResumeEvents,
    reserved,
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
    reserved, reserved, reserved,
    512 * 1024,
    384 * 1024
};

/* Menus. RetroConsole runs its own event loop while it waits for input;
 * macshell.c hands menu clicks and Cmd-keys to it through
 * console_menus_install(). Edit is for desk accessories. */
resource 'MBAR' (128) { { 128, 129, 130 } };

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About MacShell\311", noicon, nokey, nomark, plain;
        "-",                  noicon, nokey, nomark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, allEnabled, enabled, "File",
    {
        "Quit", noicon, "Q", nomark, plain
    }
};

resource 'MENU' (130, "Edit") {
    130, textMenuProc, 0x7FFFFFFD, enabled, "Edit",
    {
        "Undo",  noicon, "Z", nomark, plain;
        "-",     noicon, nokey, nomark, plain;
        "Cut",   noicon, "X", nomark, plain;
        "Copy",  noicon, "C", nomark, plain;
        "Paste", noicon, "V", nomark, plain;
        "Clear", noicon, nokey, nomark, plain
    }
};
