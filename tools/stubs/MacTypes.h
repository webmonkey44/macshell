#pragma once
typedef unsigned char Boolean; typedef signed char SInt8; typedef short SInt16;
typedef long SInt32; typedef unsigned short UInt16; typedef unsigned long UInt32;
typedef short OSErr; typedef long OSType;
typedef char *Ptr; typedef Ptr *Handle;
typedef unsigned char Str255[256]; typedef unsigned char *StringPtr;
typedef struct { short v, h; } Point;
typedef struct { short top, left, bottom, right; } Rect;
#define noErr 0
#define true 1
#define false 0
#define nil 0
#define pascal
typedef void *UniversalProcPtr;
