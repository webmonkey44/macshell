#pragma once
#include <MacTypes.h>
typedef struct { short vRefNum; OSType fType; short versNum; Str255 fName; } AppFile;
void CountAppFiles(short*, short*);
void GetAppFiles(short, AppFile*);
void ClrAppFiles(short);
