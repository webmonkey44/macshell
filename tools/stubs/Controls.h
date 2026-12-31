#pragma once
#include <Quickdraw.h>
typedef Handle ControlHandle;
ControlHandle NewControl(WindowPtr, const Rect*, const unsigned char*, Boolean, short, short, short, short, long);
void SetControlMaximum(ControlHandle, short);
void SetControlValue(ControlHandle, short);
short GetControlValue(ControlHandle);
short GetControlMaximum(ControlHandle);
void Draw1Control(ControlHandle);
short TrackControl(ControlHandle, Point, void*);
short TestControl(ControlHandle, Point);
void HideControl(ControlHandle);
void ShowControl(ControlHandle);
void SizeControl(ControlHandle, short, short);
void MoveControl(ControlHandle, short, short);
void HiliteControl(ControlHandle, short);
void DisposeControl(ControlHandle);
