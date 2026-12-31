#pragma once
#include <MacTypes.h>
typedef struct { Rect bounds; } BitMap;
typedef struct GrafPortRec { Rect portRect; BitMap portBits;
                             short txFont, txSize, txFace; } GrafPort, *GrafPtr;
typedef struct { GrafPtr thePort; BitMap screenBits; } QDGlobals;
extern QDGlobals qd;
typedef struct { short pixelSize; } PixMapRec; typedef PixMapRec **PixMapHandle;
typedef struct { PixMapHandle gdPMap; } GDeviceRec; typedef GDeviceRec **GDHandle;
GDHandle GetMainDevice(void);
void InitGraf(void*); void SetPort(GrafPtr); void MoveTo(short,short);
void DrawString(const unsigned char*); void EraseRect(const Rect*);
void FrameRect(const Rect*); void InsetRect(Rect*,short,short);
void SetRect(Rect*,short,short,short,short);
Boolean PtInRect(Point, const Rect*); void GlobalToLocal(Point*);
void InitCursor(void); void TextFont(short); void TextSize(short);
short StringWidth(const unsigned char*);
void TextFace(short); void ForeColor(long);
typedef struct { short ascent, descent, widMax, leading; } FontInfo;
void GetFontInfo(FontInfo*);
void ScrollRect(const Rect*, short, short, Handle);
void InvalRect(const Rect*);
#define bold 1
#define italic 2
#define underline 4
#define condense 32
#define normal 0
typedef Handle RgnHandle;
RgnHandle NewRgn(void); void DisposeRgn(RgnHandle);
void BackColor(long); void TextMode(short);
#define srcOr 1
#define srcCopy 0
void GetClip(RgnHandle); void SetClip(RgnHandle); void ClipRect(const Rect*);
void PaintRect(const Rect*); void InvertRect(const Rect*);
void PenNormal(void); void LineTo(short,short);
void DrawText(const void*, short, short);
