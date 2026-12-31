#pragma once
#include <MacTypes.h>
void MaxApplZone(void); void HLock(Handle); void HUnlock(Handle);
long FreeMem(void); long MaxBlock(void);
void DisposeHandle(Handle);
Handle NewHandle(long);
long GetHandleSize(Handle);
