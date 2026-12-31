#pragma once
#include <MacTypes.h>
typedef enum { OSTrap, ToolTrap } TrapType;
long NGetTrapAddress(short, TrapType);
/* HiWord/LoWord are deliberately NOT defined here. Retro68's Universal
 * Interfaces do not provide them, which is why every frontend carries
 * its own #ifndef block. Defining them would hide a missing block --
 * exactly how macshellNative reached a real build without one. */
