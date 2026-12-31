/*
 * mactrap.c -- see mactrap.h.
 *
 * The trap-availability test is the one from Apple's Technical Note
 * on the subject: compare the trap's address with _Unimplemented's.
 * The toolbox-trap count differs between the 64K ROM and later, which
 * is why the range check comes first -- asking for a trap number past
 * the end of the table on an old ROM is itself unsafe.
 */

#include "mactrap.h"
#include <string.h>
#include <stdio.h>

#ifdef MAC_PORT

#include <MacTypes.h>
#include <OSUtils.h>
#include <Traps.h>
#include <Gestalt.h>
#include <LowMem.h>
#include <MacMemory.h>   /* BlockMove */
#include <MixedMode.h>    /* RoutineDescriptor, _MixedModeMagic */

#define TRAP_UNIMPLEMENTED  0xA89F
#define TRAP_GESTALT        0xA1AD
#define TRAP_INITGRAF       0xA86E
#define TRAP_HIGH_TOOLBOX   0xAA6E

static short toolbox_trap_count(void) {
    /* If these two addresses match, the table is the small one. */
    if (NGetTrapAddress(TRAP_INITGRAF, ToolTrap) ==
        NGetTrapAddress(TRAP_HIGH_TOOLBOX, ToolTrap))
        return 0x200;
    return 0x400;
}

int mac_trap_available(short trapNumber) {
    TrapType tt = (trapNumber & 0x0800) ? ToolTrap : OSTrap;
    short num = trapNumber;

    if (tt == ToolTrap) {
        num &= 0x07FF;
        if (num >= toolbox_trap_count()) return 0;
    }
    return NGetTrapAddress(num, tt) !=
           NGetTrapAddress(TRAP_UNIMPLEMENTED, ToolTrap);
}

static int gestalt_bit(long selector, int bit) {
    long v;
    return mac_gestalt(selector, &v) && (v & (1L << bit));
}

int mac_has_fsspec(void)     { return gestalt_bit(gestaltFSAttr, gestaltHasFSSpecCalls); }
int mac_has_findfolder(void) { return gestalt_bit(gestaltFindFolderAttr, gestaltFindFolderPresent); }
int mac_has_procmgr(void)    { return gestalt_bit(gestaltOSAttr, gestaltLaunchControl); }
int mac_has_alias(void)      { return gestalt_bit(gestaltAliasMgrAttr, gestaltAliasMgrPresent); }

int mac_gestalt(long selector, long *out) {
    long v = 0;
    static int checked, present;

    /* The availability test is done once: it is not free, and the
     * answer cannot change while the program runs. */
    if (!checked) {
        present = mac_trap_available((short)TRAP_GESTALT);
        checked = 1;
    }
    if (!present) return 0;
    if (Gestalt(selector, &v) != noErr) return 0;
    if (out) *out = v;
    return 1;
}

int mac_has_color_qd(void) {
    long v = 0;
    /* gestaltQuickdrawVersion is itself only meaningful if Gestalt
     * exists; without it we are certainly on a machine old enough to
     * have no Color QuickDraw. */
    if (!mac_gestalt(gestaltQuickdrawVersion, &v)) return 0;
    return v >= 0x0100;
}

/* ---- trap patch detection ------------------------------------------ */

/* The ROM's address range. A trap still dispatching into ROM is
 * unpatched; one pointing anywhere else has been replaced, and the
 * replacement lives in the System heap. */
static int rom_range(unsigned long *lo, unsigned long *hi) {
    long size = 0;
    Ptr  base = LMGetROMBase();
    if (base == 0) return 0;
    if (Gestalt(gestaltROMSize, &size) != noErr || size <= 0) return 0;
    *lo = (unsigned long)base;
    *hi = *lo + (unsigned long)size;
    return 1;
}

int mac_trap_is_patched(short trapNumber) {
    unsigned long lo, hi, addr;
    if (!rom_range(&lo, &hi)) return -1;
    addr = (unsigned long)NGetTrapAddress(trapNumber, ToolTrap);
    if (addr == 0) return -1;
    return (addr < lo || addr >= hi) ? 1 : 0;
}

int mac_trap_patch_scan(long *total, long *patched) {
    unsigned long lo, hi;
    short count, i;
    long n = 0, p = 0;

    if (!rom_range(&lo, &hi)) return -1;

    /* BOUNDED BY THE TABLE'S REAL SIZE. Reading past the end on a 64K
     * ROM is itself unsafe -- the reason toolbox_trap_count() exists --
     * so the scan must not simply run to 0x3FF and hope. */
    count = toolbox_trap_count();

    for (i = 0; i < count; i++) {
        unsigned long addr =
            (unsigned long)NGetTrapAddress((short)(0xA800 | i), ToolTrap);
        n++;
        if (addr != 0 && (addr < lo || addr >= hi)) p++;
    }

    if (total)   *total = n;
    if (patched) *patched = p;
    return 0;
}

/* Taken from the toolchain's own trap-number enums rather than a table
 * written from memory: a remembered trap number that is wrong would be
 * worse than no name at all. These are the calls extensions patch most
 * often, so which of them have been taken over says something concrete.
 */
typedef struct { short trap; const char *name; } WatchedTrap;

static const WatchedTrap kWatched[] = {
    { _GetNextEvent,  "GetNextEvent"  },
    { _WaitNextEvent, "WaitNextEvent" },
    { _NewWindow,     "NewWindow"     },
    { _GetResource,   "GetResource"   },
    { _DrawString,    "DrawString"    },
    { _SysBeep,       "SysBeep"       },
    { _ExitToShell,   "ExitToShell"   }
};
#define N_WATCHED ((int)(sizeof(kWatched) / sizeof(kWatched[0])))

int mac_trap_watched_count(void) { return N_WATCHED; }

int mac_trap_watched(int index, const char **name, int *patched) {
    if (index < 0 || index >= N_WATCHED) return -1;
    if (name)    *name    = kWatched[index].name;
    if (patched) *patched = mac_trap_is_patched(kWatched[index].trap);
    return 0;
}

/* ---- naming the processor ------------------------------------------- */

int mac_cpu_name(long v, char *out, int cap) {
    const char *n = 0;

    if (!out || cap < 8) return 0;

    switch (v) {
        /* Named by the constants, not by their values, so a typo here
         * is a compile error rather than a wrong answer. */
        case gestaltCPU68000:  n = "MC68000";           break;
        case gestaltCPU68010:  n = "MC68010";           break;
        case gestaltCPU68020:  n = "MC68020";           break;
        case gestaltCPU68030:  n = "MC68030";           break;
        case gestaltCPU68040:  n = "MC68040";           break;
        case gestaltCPU601:    n = "PowerPC 601";       break;
        case gestaltCPU603:    n = "PowerPC 603";       break;
        case gestaltCPU604:    n = "PowerPC 604";       break;
        case gestaltCPU603e:   n = "PowerPC 603e";      break;
        case gestaltCPU603ev:  n = "PowerPC 603ev";     break;
        case gestaltCPU750:    n = "PowerPC 750 (G3)";  break;
        case gestaltCPU604e:   n = "PowerPC 604e";      break;
        case gestaltCPU604ev:  n = "PowerPC 604ev";     break;
        case gestaltCPUG4:     n = "PowerPC G4";        break;
        default: break;
    }

    if (n) {
        strncpy(out, n, (size_t)cap - 1);
        out[cap - 1] = '\0';
        return 1;
    }

    /* Unknown. The RAW VALUE is reported, because it can be looked up
     * and a guessed name cannot be un-learned. The 0x0100 bit marks the
     * PowerPC family, which is worth saying even when the model is not
     * recognised. */
    if (v >= 0x0100) sprintf(out, "PowerPC (0x%04lX)", v);
    else             sprintf(out, "68k (%ld)", v);
    return 0;
}

/* ---- native versus 68k patches ------------------------------------- */

/* What kind of code sits at a patched trap. See the note in mactrap.h
 * for why a routine descriptor is the signal.
 *
 * The descriptor is read FIELD BY FIELD through the real struct rather
 * than by counting bytes into it: RoutineDescriptor is defined by the
 * toolchain and its layout is not this file's business to remember. */
static int patch_kind(unsigned long addr) {
    RoutineDescriptor *rd = (RoutineDescriptor *)addr;

    if (addr == 0) return -1;
    if (rd->goMixedModeTrap != _MixedModeMagic) return 0;   /* plain 68k */
    /* A descriptor with no routines in it is malformed; say unknown
     * rather than guess. */
    if (rd->routineCount > 0 && rd->routineRecords[0].ISA == kPowerPCISA)
        return 1;                                           /* native */
    if (rd->routineRecords[0].ISA == kM68kISA) return 0;
    return -1;
}

int mac_trap_patch_kinds(long *native, long *emulated68k, long *unknown) {
    unsigned long lo, hi;
    short count, i;
    long nat = 0, old = 0, unk = 0;

    if (!rom_range(&lo, &hi)) return -1;
    count = toolbox_trap_count();

    for (i = 0; i < count; i++) {
        unsigned long addr =
            (unsigned long)NGetTrapAddress((short)(0xA800 | i), ToolTrap);
        int k;
        if (addr == 0 || (addr >= lo && addr < hi)) continue;  /* unpatched */
        k = patch_kind(addr);
        if (k == 1)      nat++;
        else if (k == 0) old++;
        else             unk++;
    }

    if (native)      *native = nat;
    if (emulated68k) *emulated68k = old;
    if (unknown)     *unknown = unk;
    return 0;
}

/* ---- the System ROM ------------------------------------------------ */

long mac_rom_size(void) {
    unsigned long lo, hi;
    if (!rom_range(&lo, &hi)) return 0;
    return (long)(hi - lo);
}

int mac_rom_read(unsigned long offset, void *buf, int len) {
    unsigned long lo, hi, size;

    if (!buf || len <= 0) return -1;
    if (!rom_range(&lo, &hi)) return -1;

    size = hi - lo;
    if (offset >= size) return 0;              /* end of file */
    /* Trimmed rather than refused: asking for more than is left is a
     * reasonable thing to do at the end of a dump. */
    if (offset + (unsigned long)len > size) len = (int)(size - offset);

    BlockMove((Ptr)(lo + offset), (Ptr)buf, (Size)len);
    return len;
}

#else  /* not MAC_PORT */

/* The desktop builds have no Toolbox and no trap table. Reporting zero
 * patches would read as "nothing has patched anything", which is a
 * different and false claim, so these decline instead. */
int mac_trap_is_patched(short trapNumber) { (void)trapNumber; return -1; }

int mac_trap_patch_scan(long *total, long *patched) {
    (void)total; (void)patched;
    return -1;
}

int mac_trap_patch_kinds(long *native, long *emulated68k, long *unknown) {
    (void)native; (void)emulated68k; (void)unknown;
    return -1;
}

int mac_cpu_name(long v, char *out, int cap) {
    (void)v;
    if (!out || cap < 5) return 0;
    strncpy(out, "host", (size_t)cap - 1);
    out[cap - 1] = '\0';
    return 0;
}

long mac_rom_size(void) { return 0; }

int mac_rom_read(unsigned long offset, void *buf, int len) {
    (void)offset; (void)buf; (void)len;
    return -1;
}

int mac_trap_watched_count(void) { return 0; }

int mac_trap_watched(int index, const char **name, int *patched) {
    (void)index; (void)name; (void)patched;
    return -1;
}

#endif /* MAC_PORT */
