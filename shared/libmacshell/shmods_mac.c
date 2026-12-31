/*
 * shmods_mac.c -- see shmods.h. The Folder Manager half.
 */

#include <MacTypes.h>
#include <Files.h>
#include <Folders.h>

#include <string.h>

#include "shmods.h"
#include "mactrap.h"
#include <OSUtils.h>   /* SysEnvirons */

/* The four folders, in listing order: what is enabled first, then what
 * has been set aside. Extensions before control panels within each,
 * because that is the order they load in. */
typedef struct { OSType folder; int active, cdev; } ModFolder;

static const ModFolder kFolders[] = {
    { kExtensionFolderType,            1, 0 },
    { kControlPanelFolderType,         1, 1 },
    { kExtensionDisabledFolderType,    0, 0 },
    { kControlPanelDisabledFolderType, 0, 1 }
};
#define N_FOLDERS ((int)(sizeof(kFolders) / sizeof(kFolders[0])))

/* The iterator packs which folder and how far into it, so no state is
 * held between calls -- the same approach shproc_next takes, and for
 * the same reason: a fixed cost beats a list on a machine with a few
 * hundred K. */
#define ITER_FOLDER(i)   ((int)((i) >> 16))
#define ITER_INDEX(i)    ((short)((i) & 0xFFFF))
#define ITER_MAKE(f, x)  (((long)(f) << 16) | (long)(x))

static void pstr_to_c(const unsigned char *p, char *out, int cap) {
    int n = p[0], i;
    if (n > cap - 1) n = cap - 1;
    for (i = 0; i < n; i++) out[i] = (char)p[i + 1];
    out[n] = '\0';
}

/* Is this a thing the System loads, or just a file someone left in the
 * folder? Only the known types are reported: a README in the Extensions
 * folder is not an extension, and listing it would make the output
 * untrustworthy. */
static int is_module_type(OSType t) {
    return t == 'INIT' || t == 'cdev' || t == 'RDEV' ||
           t == 'appe' || t == 'scri';
}

int shmods_next(long *iter, ShModInfo *out, int includeInactive) {
    int f;
    short idx;

    if (!iter || !out) return 0;

    f   = ITER_FOLDER(*iter);
    idx = ITER_INDEX(*iter);

    while (f < N_FOLDERS) {
        short vref;
        long  dirID;
        CInfoPBRec pb;
        Str255 name;

        if (!includeInactive && !kFolders[f].active) {
            /* Skipped wholesale rather than filtered per file: the
             * disabled folders may hold hundreds of items and there is
             * no reason to walk them when they were not asked for. */
            f++; idx = 1; continue;
        }
        if (idx < 1) idx = 1;

        if (!mac_has_findfolder()) {
            /* System 6: INITs and cdevs sit loose in the System Folder,
             * and nothing is ever disabled by folder. */
            SysEnvRec env;
            WDPBRec wd;
            if (f != 0 || SysEnvirons(1, &env) != noErr) { f = N_FOLDERS; break; }
            memset(&wd, 0, sizeof(wd));
            wd.ioVRefNum = env.sysVRefNum;
            if (PBGetWDInfoSync(&wd) != noErr) { f = N_FOLDERS; break; }
            vref  = wd.ioWDVRefNum;
            dirID = wd.ioWDDirID;
        } else if (FindFolder(kOnSystemDisk, kFolders[f].folder,
                       kDontCreateFolder, &vref, &dirID) != noErr) {
            /* A system without an Extensions (Disabled) folder has
             * simply never disabled anything -- not an error. */
            f++; idx = 1; continue;
        }

        memset(&pb, 0, sizeof(pb));
        pb.hFileInfo.ioNamePtr   = name;
        pb.hFileInfo.ioVRefNum   = vref;
        pb.hFileInfo.ioDirID     = dirID;
        pb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&pb) != noErr) { f++; idx = 1; continue; }

        idx++;                                  /* next time, next file */

        if (pb.hFileInfo.ioFlAttrib & 0x10) continue;      /* a folder */
        if (!is_module_type(pb.hFileInfo.ioFlFndrInfo.fdType)) continue;

        memset(out, 0, sizeof(*out));
        pstr_to_c((const unsigned char *)name, out->name, sizeof(out->name));
        {
            OSType t = pb.hFileInfo.ioFlFndrInfo.fdType;
            out->type[0] = (char)((t >> 24) & 0xFF);
            out->type[1] = (char)((t >> 16) & 0xFF);
            out->type[2] = (char)((t >> 8) & 0xFF);
            out->type[3] = (char)(t & 0xFF);
            out->type[4] = '\0';
        }
        /* BOTH forks. An extension is almost entirely resource fork and
         * the data fork alone would report nearly all of them as 0 --
         * the same trap `ls` fell into. */
        out->sizeK = (long)((pb.hFileInfo.ioFlLgLen +
                             pb.hFileInfo.ioFlRLgLen) / 1024);
        out->active         = kFolders[f].active;
        out->isControlPanel = mac_has_findfolder()
                            ? kFolders[f].cdev
                            : pb.hFileInfo.ioFlFndrInfo.fdType == 'cdev';

        *iter = ITER_MAKE(f, idx);
        return 1;
    }

    *iter = ITER_MAKE(f, 0);
    return 0;
}
