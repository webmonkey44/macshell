#pragma once
#include <MacTypes.h>
typedef struct { short what; long message; long when; Point where; short modifiers; } EventRecord;
Boolean WaitNextEvent(short, EventRecord*, long, Handle);
long TickCount(void);
#define everyEvent -1
#define mouseDown 1
#define keyDown 3
#define autoKey 5
#define updateEvt 6
#define activateEvt 8
#define charCodeMask 0x000000FF
/* The virtual key code, in the second byte of the event message. Needed
 * because Option chords have to be decoded from the physical key: the
 * KCHR turns Option-O into a glyph, and Option-E and friends into dead
 * keys that produce no character at all. */
#define keyCodeMask  0x0000FF00
#define cmdKey 0x0100
#define activeFlag 1
#define shiftKey 0x0200
#define optionKey 0x0800
#define controlKey 0x1000

/* Event-class masks, for asking WaitNextEvent to leave keystrokes in
 * the queue while pausing -- see scr_napms(). */
#define keyDownMask  0x0008
#define autoKeyMask  0x0020
#define updateMask   0x0040
void FlushEvents(short, short);
void ExitToShell(void);
void SysBeep(short);
