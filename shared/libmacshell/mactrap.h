/*
 * mactrap.h -- "is this Toolbox call actually here?"
 *
 * WHY THIS EXISTS
 * A Macintosh Plus running System 6 bombs with "unimplemented trap" the
 * instant you call something its ROM and System do not provide. Two
 * routines the shell wanted are exactly in that category:
 *
 *   Gestalt          arrived in System 6.0.4. On anything earlier the
 *                    trap is not patched in and calling it is fatal.
 *   GetMainDevice    part of Color QuickDraw, which a 68000 machine
 *                    does not have at all.
 *
 * Guarding on machine type or System version is the wrong test -- the
 * right question is whether the trap is present, which is what Apple's
 * own guidance says to ask. The check compares the trap's address
 * against the address of _Unimplemented: if they match, the routine is
 * not there.
 *
 * Everything the shell reports through these is optional. When a trap
 * is missing the caller gets a clear "unknown" rather than a bomb, so
 * `fastfetch` and `/proc` still work on a Plus -- they simply say less.
 */
#pragma once

#ifdef MAC_PORT

/* Is the Toolbox/OS trap with this number implemented on this machine? */
int mac_trap_available(short trapNumber);

/* Gestalt, but safe. Returns 1 and fills `out` on success; returns 0 if
 * Gestalt is absent or the selector is unknown, leaving `out` alone.
 * Every Gestalt call in the shell goes through this. */
int mac_gestalt(long selector, long *out);

/* System 7 managers, each asked of Gestalt by its own bit. On System 6
 * these say no and the caller takes its older path (or reports that the
 * feature needs System 7). Never call the System 7 routine without one. */
int mac_has_fsspec(void);        /* FSMakeFSSpec, FSp* calls */
int mac_has_findfolder(void);    /* FindFolder */
int mac_has_procmgr(void);       /* Process Manager: GetProcessInformation... */
int mac_has_alias(void);         /* Alias Manager: NewAlias... */

/* Non-zero when Color QuickDraw is present. Anything that touches a
 * GDevice must ask first: on a Plus there are no graphics devices. */
int mac_has_color_qd(void);



#endif /* MAC_PORT */

/* Names the CPU from a gestaltNativeCPUtype value.
 *
 * ONE PLACE, and built from the toolchain's own gestaltCPU* constants
 * rather than hex literals. There were three separate hand-written
 * tables before this -- in fastfetch.c, in procfs.c and in
 * macmodels.json -- and all three were wrong, in two different ways:
 *
 *   - every PowerPC entry was shifted, so 0x0109 (a 604e, as in a
 *     7600) was reported as a 7400 by one and a 750 by the other
 *   - the 68k entries started at 1, but gestaltCPU68000 is ZERO, so
 *     every 68k machine was named one generation too low
 *
 * A comment in fastfetch.c explained a previous correction to exactly
 * this, reasoned from an assumption about what 0x0109 meant instead of
 * from Gestalt.h. Using the header's constants makes the class of
 * mistake impossible: the values come from the same place the system
 * gets them.
 *
 * An UNRECOGNISED value is written as "PowerPC (0x010D)" or similar
 * rather than guessed at. A raw number can be looked up; a wrong name
 * sends the reader somewhere else entirely.
 *
 * Returns 1 if the value was recognised, 0 if the raw form was used. */
int mac_cpu_name(long gestaltCpuType, char *out, int cap);

/* ---- who has patched the Toolbox -----------------------------------
 *
 * A system extension works by TRAP PATCHING: it copies itself into the
 * System heap, saves the address a Toolbox trap currently dispatches to,
 * and installs its own in the trap table. After that it IS that Toolbox
 * call as far as any caller can tell. There is no kernel here and no
 * boundary it had to cross -- the System and every application already
 * share one address space.
 *
 * So "has anything patched the Toolbox" is answerable: walk the trap
 * table and see which entries no longer point into ROM.
 *
 * WHAT THIS CANNOT TELL YOU, and it matters for reading the number:
 *
 *   - WHOSE patch it is. Nothing records which extension installed
 *     which patch, and Apple's patches live in the same System heap as
 *     everybody else's.
 *   - System software patches ROM HEAVILY on its own account. On System
 *     7 a large count is normal and means nothing is wrong. The figure
 *     is "entries not pointing at ROM", not "third-party patches", and
 *     is most useful COMPARED -- before and after installing something.
 *
 * Returns 0 on success. */
int mac_trap_patch_scan(long *total, long *patched);

/* One trap: 1 patched, 0 pointing into ROM, -1 if it cannot be told. */
int mac_trap_is_patched(short trapNumber);

/* The Toolbox calls extensions most often take over, named.
 *
 * The list lives on THIS side of the interface because the trap numbers
 * come from the toolchain's own `_GetNextEvent`-style enums, which are
 * Mac-only -- and commands.c, which prints the result, is shared with
 * the desktop builds and cannot include a Toolbox header. Keeping the
 * knowledge here is what lets the caller stay portable.
 *
 * mac_trap_watched() writes the call's name and whether it is patched
 * (1, 0, or -1 for unknown). Returns 0 while `index` is in range. */
int mac_trap_watched_count(void);
int mac_trap_watched(int index, const char **name, int *patched);


/* ---- native versus 68k patches --------------------------------------
 *
 * A patched trap does not say WHAT KIND of code took it over, and on a
 * PowerPC machine that is the interesting half of the question.
 *
 * It is answerable. A trap patched by PowerPC-native code cannot hold
 * raw PPC instructions -- the 68k emulator would try to execute them --
 * so it holds a ROUTINE DESCRIPTOR instead: a small structure beginning
 * with the Mixed Mode Manager's magic A-trap (_MixedModeMagic, 0xAAFE)
 * whose routineRecords say which instruction set the real code is in.
 * That is how the emulator knows to hand control to the native side.
 *
 * So: read the first word at the trap's address. Not 0xAAFE and it is
 * plain 68k code. 0xAAFE and the descriptor itself says kPowerPCISA or
 * kM68kISA.
 *
 * WHAT THIS STILL CANNOT SAY: whose patch it is. A routine descriptor
 * records an instruction set, not an owner.
 *
 * Returns 0 on success and fills the three counts, which sum to the
 * patched total. */
int mac_trap_patch_kinds(long *native, long *emulated68k, long *unknown);

/* ---- the System ROM -------------------------------------------------
 *
 * The ROM's range is already known here -- LMGetROMBase and
 * gestaltROMSize are what the trap scan above compares against -- so
 * exposing it as readable bytes costs almost nothing and makes the ROM
 * inspectable: /proc/rom and `dump rom`.
 *
 * READ ONLY, and unlike process memory that is not a decision anyone
 * had to make: it is read-only memory. Reading it cannot disturb a
 * running system, which makes it the safest thing in this whole family
 * of commands.
 *
 * The read lives HERE rather than in procfs.c because procfs.c is
 * shared with the desktop builds and cannot touch the Toolbox.
 */

/* The ROM's size in bytes, or 0 if it cannot be determined. */
long mac_rom_size(void);

/* Copies `len` bytes from `offset` within the ROM. Returns the number
 * copied -- trimmed at the end rather than refused -- or -1. */
int  mac_rom_read(unsigned long offset, void *buf, int len);

/* Declared OUTSIDE the MAC_PORT guard, unlike everything above it.
 *
 * mactrap.c supplies real implementations on the Macintosh and
 * declining stubs elsewhere, so the declarations have to be visible in
 * both -- commands.c prints the result and is shared with the desktop
 * builds. Hiding them behind the guard made the stubs exist but be
 * uncallable, which is the worst of both. */
