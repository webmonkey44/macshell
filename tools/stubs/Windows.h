#pragma once
#include <Quickdraw.h>
typedef GrafPtr WindowPtr;
WindowPtr NewWindow(void*, const Rect*, const unsigned char*, Boolean, short, WindowPtr, Boolean, long);
void InitWindows(void); void DrawControls(WindowPtr);
short FindWindow(Point, WindowPtr*); void DragWindow(WindowPtr, Point, const Rect*);
Boolean TrackGoAway(WindowPtr, Point);
void BeginUpdate(WindowPtr); void EndUpdate(WindowPtr);
#define inMenuBar 1
#define inContent 3
#define inDrag 4
#define inGoAway 6
#define documentProc 0
#define inSysWindow 2
void SystemClick(const void*, WindowPtr);
void MoveWindow(WindowPtr, short, short, Boolean);
void SizeWindow(WindowPtr, short, short, Boolean);
void DisposeWindow(WindowPtr);
void SetWTitle(WindowPtr, const unsigned char*);
void ShowWindow(WindowPtr); void SelectWindow(WindowPtr);
short GrowWindow(WindowPtr, Point, const Rect*);
