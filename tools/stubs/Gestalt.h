#pragma once
#include <MacTypes.h>
short Gestalt(long, long*);
#define gestaltSystemVersion 1
#define gestaltLogicalRAMSize 2
#define gestaltPhysicalRAMSize 3
#define gestaltNativeCPUtype 4
#define gestaltFPUType 5
#define gestaltQuickdrawVersion 6
#define gestaltVMAttr 7
#define gestaltSoundAttr 8
#define gestaltMachineType 9
#define gestaltUserVisibleMachineName 10
#define gestaltROMVersion 11
#define gestaltROMSize 12
