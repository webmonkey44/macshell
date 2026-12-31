/*
 * posixdir.c -- opendir/readdir/closedir over the shell's filesystem
 * layer.
 *
 * posix/dirent.h shadows Retro68's <dirent.h>, which is a bare
 *     #error "<dirent.h> not supported"
 * and it used to declare these three without implementing them, on the
 * reasoning that with ENABLE_BROWSER off nothing would call them. The
 * linker disagreed: files.c reaches them from the TAB-COMPLETION path,
 * which is on (ENABLE_TABCOMP is what supplies free_chararray -- see
 * NANO-PORT-PLAN.md). So they are implemented rather than removed,
 * because tab completion is worth having.
 *
 * Built over shfs_opendir/shfs_readdir so path resolution stays in ONE
 * place. stat() in posixfs.c goes through the same layer; two walks of
 * HFS that could disagree is exactly what this port does not need.
 *
 * SEPARATE FROM posixfs.c on purpose. That file implements stat() and
 * must be compiled with the toolchain's real <sys/stat.h> and NO shim
 * in front of it. This one is the opposite: it implements the shim's
 * own declarations, so it must see posix/dirent.h. Keeping them in one
 * file would mean one include path that has to be both.
 *
 * MEMORY: a fixed pool, no allocation -- the same policy as shellfs.h,
 * and for the same reason. nano's tab completion has one directory
 * open at a time; four is already generous on a machine with a few
 * hundred K.
 */

#include <dirent.h>
#include <string.h>

#include "shellfs.h"

/* The type posix/dirent.h forward-declares. Defined here so callers
 * only ever see an opaque DIR, as POSIX intends. */
struct __dirstream {
    int           inUse;
    ShDir         d;
    struct dirent ent;
};

#define MAX_OPEN_DIRS 4
static struct __dirstream gPool[MAX_OPEN_DIRS];

DIR *opendir(const char *name) {
    int i;
    if (!name) return 0;
    for (i = 0; i < MAX_OPEN_DIRS; i++) {
        if (!gPool[i].inUse) break;
    }
    if (i == MAX_OPEN_DIRS) return 0;        /* pool exhausted */
    memset(&gPool[i], 0, sizeof(gPool[i]));
    if (shfs_opendir(name, &gPool[i].d) != 0) return 0;
    gPool[i].inUse = 1;
    return &gPool[i];
}

/* Returns a pointer into the DIR, valid until the next readdir on the
 * same handle -- which is what POSIX promises and what nano assumes:
 * it copies d_name before calling again. */
struct dirent *readdir(DIR *d) {
    ShDirEnt e;
    if (!d || !d->inUse) return 0;
    if (shfs_readdir(&d->d, &e) != 1) return 0;   /* 0 = end, -1 = error */

    /* HFS has no inode numbers. Zero is the honest answer, and nano
     * never looks at d_ino -- it uses d_name alone. */
    d->ent.d_ino = 0;
    strncpy(d->ent.d_name, e.name, NAME_MAX);
    d->ent.d_name[NAME_MAX] = '\0';
    return &d->ent;
}

int closedir(DIR *d) {
    if (!d || !d->inUse) return -1;
    shfs_closedir(&d->d);
    d->inUse = 0;
    return 0;
}
