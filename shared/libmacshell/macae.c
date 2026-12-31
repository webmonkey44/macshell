/*
 * macae.c -- see macae.h.
 *
 * 'oapp' needs nothing. 'odoc' and 'pdoc' are refused: neither the
 * shell nor the server has documents. 'quit' sets a flag that the main
 * loop checks, so the program leaves through its normal way out (the
 * server stops sshd first).
 */
#include <MacTypes.h>
#include <AppleEvents.h>
#include <Gestalt.h>
#include "mactrap.h"
#include "macae.h"

static int gHaveAE, gQuitRequested;

static pascal OSErr HandleOpenApp(const AppleEvent *e, AppleEvent *reply, long refcon)
{
    (void)e; (void)reply; (void)refcon;
    return noErr;
}

static pascal OSErr HandleDoc(const AppleEvent *e, AppleEvent *reply, long refcon)
{
    (void)e; (void)reply; (void)refcon;
    return errAEEventNotHandled;
}

static pascal OSErr HandleQuit(const AppleEvent *e, AppleEvent *reply, long refcon)
{
    (void)e; (void)reply; (void)refcon;
    gQuitRequested = 1;
    return noErr;
}

int mac_ae_init(void)
{
    long v;

    if (!mac_gestalt(gestaltAppleEventsAttr, &v) ||
        !(v & (1L << gestaltAppleEventsPresent)))
        return 0;
    AEInstallEventHandler(kCoreEventClass, kAEOpenApplication,
                          NewAEEventHandlerUPP(HandleOpenApp), 0, false);
    AEInstallEventHandler(kCoreEventClass, kAEOpenDocuments,
                          NewAEEventHandlerUPP(HandleDoc), 0, false);
    AEInstallEventHandler(kCoreEventClass, kAEPrintDocuments,
                          NewAEEventHandlerUPP(HandleDoc), 0, false);
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication,
                          NewAEEventHandlerUPP(HandleQuit), 0, false);
    gHaveAE = 1;
    return 1;
}

void mac_ae_event(EventRecord *e)
{
    if (gHaveAE) AEProcessAppleEvent(e);
}

int mac_ae_quit_requested(void)
{
    return gQuitRequested;
}
