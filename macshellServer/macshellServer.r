#include "Retro68APPL.r"

/* Background only: no menu bar, no window, never in front. Not
 * high-level-event aware, so at Shut Down the system simply ends it.
 * Memory: the shell (as MacShell) plus about 60K for the server. */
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
    notHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved, reserved, reserved,
    640 * 1024,
    448 * 1024
};
