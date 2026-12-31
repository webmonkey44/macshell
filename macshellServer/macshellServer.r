#include "Retro68APPL.r"

/* Background only: no menu bar, no window, never in front.
 * High-level-event aware: it answers the required Apple events
 * (macae.c), so Shut Down stops sshd cleanly through 'quit', and the
 * shell's `kill` can send 'quit' (AESend refuses senders that are not
 * aware). Memory: the shell (as MacShell) plus about 60K for the
 * server. */
resource 'SIZE' (-1) {
    reserved,
    ignoreSuspendResumeEvents,
    reserved,
    canBackground,
    multiFinderAware,
    onlyBackground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    isHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved, reserved, reserved,
    640 * 1024,
    448 * 1024
};
