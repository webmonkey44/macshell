/*
 * shmods.h -- the system extensions, for `lsmod`.
 *
 * WHAT A "MODULE" IS ON THIS SYSTEM. Classic Mac OS has no loadable
 * kernel modules. What it has, and what `lsmod` reports here, is the
 * set of things the System loads at startup to extend itself:
 *
 *   'INIT'  a system extension, from the Extensions folder
 *   'cdev'  a control panel, which may also patch the system
 *   'RDEV'  a Chooser extension -- printers, network devices
 *   'appe'  a faceless background application
 *   'scri'  a script system, for non-Roman text
 *
 * ACTIVE VERSUS INACTIVE, and the distinction is a folder rather than a
 * flag. The Extensions Manager disables an extension by MOVING it into
 * "Extensions (Disabled)" or "Control Panels (Disabled)", so what is
 * enabled is simply what sits in the live folders. That is why the
 * answer here is exact and needs no guessing.
 *
 * WHAT THIS CANNOT TELL YOU. "Active" means enabled to load at the next
 * startup, not verified running now. An extension that failed to load
 * this boot -- out of memory, wrong system version, held down shift --
 * still sits in the live folder and is still reported active. Classic
 * Mac OS keeps no registry of what actually loaded, so there is nothing
 * honest to read; `lsmod` reports the configuration, and says so.
 */
#ifndef BSD2MAC_SHMODS_H
#define BSD2MAC_SHMODS_H

#define SHMOD_NAME_MAX 63

typedef struct {
    char name[SHMOD_NAME_MAX + 1];
    char type[5];                   /* the Finder type, four characters */
    long sizeK;                     /* both forks; an extension is mostly
                                       resource fork, so the data fork
                                       alone would read as zero */
    int  active;                    /* 0 when it sits in a Disabled folder */
    int  isControlPanel;            /* a control panel rather than an
                                       extension -- different folder, and
                                       worth telling apart in a listing */
} ShModInfo;

/* Walks them. `*iter` starts at 0 and is opaque. When
 * `includeInactive` is zero only the live folders are visited.
 *
 *   long it = 0; ShModInfo m;
 *   while (shmods_next(&it, &m, wantAll)) { ... }
 */
int shmods_next(long *iter, ShModInfo *out, int includeInactive);

#endif /* BSD2MAC_SHMODS_H */
