#pragma once
#include <Quickdraw.h>
typedef Handle CharsHandle;
typedef struct { long teLength; CharsHandle hText; Rect viewRect, destRect; short lineHeight; } TERec, *TEPtr, **TEHandle;
void TEInit(void); TEHandle TENew(const Rect*, const Rect*);
void TESetText(Ptr, long, TEHandle); CharsHandle TEGetText(TEHandle);
void TESetSelect(long,long,TEHandle); void TEUpdate(const Rect*, TEHandle);
void TEKey(short, TEHandle); void TEClick(Point, Boolean, TEHandle);
void TEActivate(TEHandle); void TEDeactivate(TEHandle); void TEIdle(TEHandle);
void TEDelete(TEHandle); void TEDispose(TEHandle);
void TEInsert(Ptr, long, TEHandle); void TECalText(TEHandle);
void TEScroll(short, short, TEHandle);
