/*
 * shellfs_mac.c -- Classic Mac OS backend, using the File Manager
 * directly rather than any POSIX shim.
 *
 * Mapping Unix paths onto HFS is the whole job here. HFS uses
 * "Volume:folder:file" with colons; the shell speaks "/volume/folder/
 * file". So:
 *
 *     /                 the list of mounted volumes
 *     /Macintosh HD     a volume
 *     /Macintosh HD/System Folder/Foo
 *                       becomes "Macintosh HD:System Folder:Foo"
 *
 * That keeps every path the user types, and every path the shell
 * prints, in Unix form, which is the point of the exercise.
 *
 * Directory enumeration uses PBGetCatInfo with a rising index, which
 * is the documented way to walk an HFS directory and needs no
 * allocation -- it fills a caller-owned record each call.
 *
 * ---------------------------------------------------------------
 * NOT COMPILE-VERIFIED. There is no Retro68 toolchain in the
 * environment this was written in, so unlike shellfs_posix.c -- which
 * was built and exercised -- this has never been through a compiler.
 * Treat the first Retro68 build as a debugging pass.
 * ---------------------------------------------------------------
 */

#include "shellfs.h"
#include "procfs.h"
#include <string.h>
#include <stdio.h>

#ifdef MAC_PORT

#include <MacTypes.h>
#include <Files.h>
#include <MacMemory.h>
#include "mactrap.h"
#include <LowMem.h>   /* LMGetCurApRefNum */
#include <OSUtils.h>  /* SysEnvirons */
#include <Folders.h>   /* FindFolder, for the boot volume */
#include <Processes.h> /* GetProcessInformation, for the app folder */

/* The shell's idea of where it is, in Unix form. HFS has no per-process
 * working directory, so the shell keeps its own. */
static char gCwd[SH_PATH_MAX + 1] = "/";

/* ---- path conversion ---------------------------------------------
 *
 * THE SEPARATOR CONFLICT, which is symmetric and easy to get wrong:
 *
 *     HFS                          Unix path syntax
 *     ':' is the SEPARATOR         '/' is the SEPARATOR
 *     ':' is ILLEGAL in a name     '/' is ILLEGAL in a name
 *     '/' is LEGAL in a name       ':' is LEGAL in a name
 *
 * So a Macintosh file genuinely named "Read/Me" is perfectly legal on
 * disk, and handing that name to a shell that treats '/' as a
 * separator makes the file unreachable: `cat Read/Me` would look for
 * "Me" inside a folder "Read".
 *
 * The fix is the one macOS itself uses at its POSIX boundary: SWAP the
 * two characters in both directions. A file called "Read/Me" in the
 * Finder is "Read:Me" to this shell, and typing "Read:Me" reaches it.
 * The swap is lossless because each character is illegal in the domain
 * it is translated into -- there is no name either side can express
 * that the other cannot.
 *
 * Both directions must be applied, and applying only one is worse than
 * applying neither: names would come back unusable while paths going
 * the other way appeared to work.
 */

/* "/Macintosh HD/System Folder/x" -> "Macintosh HD:System Folder:x",
 * and a literal ':' the user typed becomes the '/' it stands for.
 * Returns 0 on success. A bare "/" has no HFS equivalent and returns
 * -1; callers treat that as "the volume list". */
static int unix_to_hfs(const char *unixPath, Str255 out) {
    char tmp[SH_PATH_MAX + 1];
    int i = 0, n = 0;
    const char *p = unixPath;

    if (!p || p[0] != '/' || p[1] == '\0') return -1;
    p++;
    while (*p && n < SH_PATH_MAX) {
        if (*p == '/')      tmp[n++] = ':';   /* separator -> separator */
        else if (*p == ':') tmp[n++] = '/';   /* literal -> literal */
        else                tmp[n++] = *p;
        p++;
    }
    tmp[n] = '\0';
    /* A VOLUME must carry its trailing colon: "Macintosh HD:" names the
     * volume, while "Macintosh HD" names a FILE by that name in the
     * default directory. Without it PBGetCatInfo fails and `cd` into a
     * disk reported "Not a directory" -- the reason no disk could be
     * browsed at all. An earlier comment here claimed the File Manager
     * tolerated its absence; it does not, for volumes. */
    {
        int comps = 0, k;
        for (k = 0; k < n; k++) if (tmp[k] == ':') comps++;
        if (comps == 0 && n > 0 && n < SH_PATH_MAX) tmp[n++] = ':';
        tmp[n] = '\0';
    }
    if (n > 255) n = 255;
    out[0] = (unsigned char)n;
    for (i = 0; i < n; i++) out[i + 1] = (unsigned char)tmp[i];
    return 0;
}

/* A Pascal name from the File Manager, converted for the shell. Any
 * '/' in an HFS name is a LITERAL character and becomes ':' here, so
 * that the shell -- which reads '/' as a separator -- can still name
 * the file. unix_to_hfs() turns it back. A ':' cannot appear in an HFS
 * name, so there is nothing to translate in that direction. */
static void pstr_to_c(const Str255 p, char *out, int cap) {
    int n = p[0], i;
    if (n > cap - 1) n = cap - 1;
    for (i = 0; i < n; i++) {
        char c = (char)p[i + 1];
        out[i] = (c == '/') ? ':' : c;
    }
    out[n] = '\0';
}

/* True for a path that names something directly inside the synthetic
 * root -- "/afile" -- which is not a real place. The root lists the
 * mounted volumes; a file can only live INSIDE one of them. Without
 * this check the HFS name came out with no volume component, the File
 * Manager applied it to the default directory, and `touch /afile`
 * quietly created a file in the application's own folder that `ls /`
 * then could not show. */
static int is_bare_root_child(const char *path) {
    const char *p;
    if (!path || path[0] != '/') return 0;
    for (p = path + 1; *p; p++) if (*p == '/') return 0;
    return path[1] != '\0';
}


/* ---- resolving a path to (volume, directory) ------------------------
 *
 * Rather than handing the File Manager a full pathname and trusting it
 * to parse the volume out, this walks the path explicitly:
 *
 *   1. find the volume by NAME with PBHGetVInfo, giving its vRefNum
 *   2. start at that volume's root directory (fsRtDirID, which is 2)
 *   3. resolve each remaining component with PBGetCatInfo, using the
 *      parent's vRefNum and dirID -- never a pathname
 *
 * The previous approach passed "Volume:Folder" in ioNamePtr with
 * ioVRefNum 0, which is documented to work but did not: every listing
 * came back with the contents of whichever disk the application was
 * installed on. Walking component by component removes the guesswork,
 * because each call is scoped to a directory we have already
 * identified rather than to "the default volume".
 */

#define FS_ROOT_DIR_ID 2

/* Copies path component `idx` (0-based, after the leading '/') into
 * `out` as a Pascal string, with the separator swap applied. Returns 0
 * when there is no such component. */
static int path_component(const char *unixPath, int idx, Str255 out) {
    const char *p = unixPath;
    int n = 0, comp = 0;

    if (!p || *p != '/') return 0;
    p++;
    for (;;) {
        if (*p == '\0' || *p == '/') {
            if (comp == idx) { out[0] = (unsigned char)n; return n > 0; }
            if (*p == '\0') return 0;
            comp++; n = 0; p++;
            continue;
        }
        if (n < 255) {
            /* a ':' typed by the user is a literal slash in HFS */
            out[1 + n] = (unsigned char)(*p == ':' ? '/' : *p);
            n++;
        }
        p++;
    }
}

/* Finds a mounted volume by name. Returns 0 and fills vRefNum. */
static int find_volume(const Str255 want, short *vRefNum) {
    HParamBlockRec pb;
    Str255 name;
    short index = 1;

    for (;;) {
        memset(&pb, 0, sizeof(pb));
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = index++;
        if (PBHGetVInfoSync(&pb) != noErr) return -1;
        if (name[0] == want[0] &&
            memcmp(name + 1, want + 1, (size_t)name[0]) == 0) {
            *vRefNum = pb.volumeParam.ioVRefNum;
            return 0;
        }
        if (index > 64) return -1;            /* no machine has this many */
    }
}

/* Resolves a Unix path to the directory it names. `isDirOut` reports
 * whether the final component is a directory; `parentDirOut` receives
 * the PARENT's dirID, which stat and open need. */
static int resolve_path(const char *unixPath, short *vRefNum, long *dirID,
                        long *parentDirOut, Str255 leafOut, int *isDirOut) {
    Str255 comp;
    short vref;
    long dir = FS_ROOT_DIR_ID, parent = FS_ROOT_DIR_ID;
    int idx = 1, isDir = 1;

    if (!path_component(unixPath, 0, comp)) return -1;   /* "/" itself */
    if (find_volume(comp, &vref) != 0) return -1;

    if (leafOut) { leafOut[0] = comp[0]; memcpy(leafOut + 1, comp + 1, comp[0]); }

    while (path_component(unixPath, idx, comp)) {
        CInfoPBRec pb;
        memset(&pb, 0, sizeof(pb));
        pb.hFileInfo.ioNamePtr = comp;
        pb.hFileInfo.ioVRefNum = vref;
        pb.hFileInfo.ioDirID = dir;          /* look INSIDE this directory */
        pb.hFileInfo.ioFDirIndex = 0;        /* by name */
        if (PBGetCatInfoSync(&pb) != noErr) return -1;
        parent = dir;
        isDir = (pb.hFileInfo.ioFlAttrib & 0x10) ? 1 : 0;
        if (isDir) dir = pb.dirInfo.ioDrDirID;
        if (leafOut) { leafOut[0] = comp[0]; memcpy(leafOut + 1, comp + 1, comp[0]); }
        idx++;
    }

    *vRefNum = vref;
    *dirID = dir;
    if (parentDirOut) *parentDirOut = parent;
    if (isDirOut) *isDirOut = isDir;
    return 0;
}

/* ---- cwd ---------------------------------------------------------- */

int shfs_getcwd(char *buf, int len) {
    strncpy(buf, gCwd, (size_t)len);
    buf[len - 1] = '\0';
    return 0;
}

int shfs_chdir(const char *path) {
    ShDirEnt e;
    if (shfs_stat(path, &e) != 0 || !e.isDir) return -1;
    strncpy(gCwd, path, SH_PATH_MAX);
    gCwd[SH_PATH_MAX] = '\0';
    return 0;
}

/* ---- directory enumeration ---------------------------------------- */

int shfs_opendir(const char *path, ShDir *d) {
    memset(d, 0, sizeof(*d));
    strncpy(d->path, path, SH_PATH_MAX);
    d->path[SH_PATH_MAX] = '\0';
    d->index = 1;                       /* PBGetCatInfo indexes from 1 */

    if (procfs_is_proc(path)) {
        d->virt = 1;
        d->index = 0;
        return procfs_opendir(path) ? 0 : -1;
    }
    if (strcmp(path, "/") != 0) {       /* a missing folder is an error, not empty */
        short vref;
        long dir, parent;
        int isDir = 0;
        if (resolve_path(path, &vref, &dir, &parent, NULL, &isDir) != 0 || !isDir)
            return -1;
    }
    return 0;                           /* volumes and folders both work */
}

/* See shellfs.h. Entries are read by index here, so deleting the one
 * just read moves the next into its slot; step back to read it. */
void shfs_readdir_removed(ShDir *d) {
    if (!d->virt && strcmp(d->path, "/") && d->index > 1) d->index--;
}

int shfs_readdir(ShDir *d, ShDirEnt *e) {
    if (d->virt) return procfs_readdir(d->path, d->index++, e);

    memset(e, 0, sizeof(*e));

    if (strcmp(d->path, "/") == 0) {
        /* The root lists mounted volumes -- and /proc, which is
         * synthetic and would otherwise be invisible to `ls /` even
         * though `cat /proc/meminfo` works. Offering it as the first
         * entry makes it discoverable. */
        HParamBlockRec pb;
        Str255 name;
        if (d->index == 1) {
            d->index++;
            strcpy(e->name, "proc");
            e->isDir = 1;
            e->size = 0;
            e->rsize = 0;
            return 1;
        }
        memset(&pb, 0, sizeof(pb));
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = (short)(d->index++ - 1);
        if (PBHGetVInfoSync(&pb) != noErr) return 0;
        pstr_to_c(name, e->name, SH_NAME_MAX + 1);
        e->isDir = 1;
        e->size = 0;
        e->rsize = 0;
        return 1;
    }

    {
        CInfoPBRec pb;
        Str255 name;
        short vref;
        long dir;

        /* Resolve the directory explicitly rather than by pathname --
         * see resolve_path(). This is what makes a listing come from
         * the disk the path names instead of the default volume. */
        if (resolve_path(d->path, &vref, &dir, NULL, NULL, NULL) != 0) return 0;

        memset(&pb, 0, sizeof(pb));
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vref;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = (short)d->index++;
        if (PBGetCatInfoSync(&pb) != noErr) return 0;
        pstr_to_c(name, e->name, SH_NAME_MAX + 1);
        e->isDir = (pb.hFileInfo.ioFlAttrib & 0x10) ? 1 : 0;
        e->size  = e->isDir ? 0 : (long)pb.hFileInfo.ioFlLgLen;
        e->rsize = e->isDir ? 0 : (long)pb.hFileInfo.ioFlRLgLen;
        e->mtime = (unsigned long)pb.hFileInfo.ioFlMdDat;
        return 1;
    }
}

void shfs_closedir(ShDir *d) { (void)d; }   /* nothing to release */

/* ---- stat and mutation -------------------------------------------- */

int shfs_stat(const char *path, ShDirEnt *e) {
    short vref;
    long dir, parent;
    Str255 leaf;
    int isDir = 0;

    if (procfs_is_proc(path)) return procfs_stat(path, e);

    if (strcmp(path, "/") == 0) {
        /* The synthetic root: always a directory, never on a volume. */
        if (e) { memset(e, 0, sizeof(*e)); strcpy(e->name, "/"); e->isDir = 1; }
        return 0;
    }

    if (resolve_path(path, &vref, &dir, &parent, leaf, &isDir) != 0)
        return -1;

    if (e) {
        memset(e, 0, sizeof(*e));
        pstr_to_c(leaf, e->name, SH_NAME_MAX + 1);
        e->isDir = isDir;
        e->size = 0;
        e->rsize = 0;
        e->mtime = 0;
        if (!isDir) {
            /* A file: ask inside the PARENT directory for its size and
             * date. resolve_path has already told us it exists. */
            CInfoPBRec pb;
            memset(&pb, 0, sizeof(pb));
            pb.hFileInfo.ioNamePtr = leaf;
            pb.hFileInfo.ioVRefNum = vref;
            pb.hFileInfo.ioDirID = parent;
            pb.hFileInfo.ioFDirIndex = 0;
            if (PBGetCatInfoSync(&pb) == noErr) {
                e->size  = (long)pb.hFileInfo.ioFlLgLen;
                e->rsize = (long)pb.hFileInfo.ioFlRLgLen;
                e->mtime = (unsigned long)pb.hFileInfo.ioFlMdDat;
            }
        }
    }
    return 0;
}

int shfs_mkdir(const char *path) {
    HParamBlockRec pb;
    Str255 hfs;
    if (procfs_is_proc(path) || is_bare_root_child(path)) return -1;
    if (unix_to_hfs(path, hfs) != 0) return -1;
    memset(&pb, 0, sizeof(pb));
    pb.fileParam.ioNamePtr = hfs;
    return PBDirCreateSync(&pb) == noErr ? 0 : -1;
}

int shfs_rmdir(const char *path)  { return shfs_unlink(path); }  /* HDelete does both */

int shfs_unlink(const char *path) {
    HParamBlockRec pb;
    Str255 hfs;
    if (procfs_is_proc(path) || unix_to_hfs(path, hfs) != 0) return -1;
    memset(&pb, 0, sizeof(pb));
    pb.fileParam.ioNamePtr = hfs;
    return PBHDeleteSync(&pb) == noErr ? 0 : -1;
}

int shfs_lock(const char *path, int op) {
    HParamBlockRec pb;
    Str255 hfs;
    OSErr e;
    if (procfs_is_proc(path) || unix_to_hfs(path, hfs) != 0) return -1;
    memset(&pb, 0, sizeof(pb));
    pb.fileParam.ioNamePtr = hfs;
    if (op == 1) e = PBHSetFLockSync(&pb);
    else if (op == 0) e = PBHRstFLockSync(&pb);
    else e = PBHGetFInfoSync(&pb);
    if (e != noErr) return -1;
    if (op >= 0) return op;
    return (pb.fileParam.ioFlAttrib & 0x01) ? 1 : 0;
}

/* Renames a file or folder in place. */
static OSErr hrename(short vref, long parent, StringPtr leaf, StringPtr name) {
    HParamBlockRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.ioParam.ioNamePtr = leaf;
    pb.ioParam.ioVRefNum = vref;
    pb.fileParam.ioDirID = parent;
    pb.ioParam.ioMisc = (Ptr)name;
    return PBHRenameSync(&pb);
}

static OSErr catmove(short vref, long parent, StringPtr leaf, long newDir) {
    CMovePBRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.ioNamePtr = leaf;
    pb.ioVRefNum = vref;
    pb.ioDirID = parent;
    pb.ioNewDirID = newDir;
    return PBCatMoveSync(&pb);
}

/* mv on one disk: PBCatMove to the new folder, then PBHRename to the
 * new name. Both forks and the Finder info go along; nothing is
 * copied. Another disk is refused: that is a copy, not a move. */
int shfs_rename(const char *from, const char *to) {
    short fv, tv;
    long fdir, fpar, tdir, tpar;
    Str255 fleaf, tleaf, name;
    int fIsDir, tIsDir, n, i;
    char todir[SH_PATH_MAX + 1];
    const char *base;

    if (procfs_is_proc(from) || procfs_is_proc(to)) return -1;
    if (resolve_path(from, &fv, &fdir, &fpar, fleaf, &fIsDir) != 0) return -1;

    base = strrchr(to, '/');
    if (!base) return -1;                     /* callers resolve paths first */
    n = (int)(base - to);
    if (n > SH_PATH_MAX) return -1;
    memcpy(todir, to, (size_t)n);
    todir[n] = 0;
    base++;
    n = (int)strlen(base);
    if (n < 1 || n > 31) return -1;           /* HFS names are 1..31 */
    name[0] = (unsigned char)n;
    for (i = 0; i < n; i++)                   /* a ':' typed is a '/' in HFS */
        name[i + 1] = (unsigned char)(base[i] == ':' ? '/' : base[i]);

    if (!strchr(from + 1, '/')) {             /* a disk: rename it by "Name:" */
        Str255 a;
        if (todir[0] || unix_to_hfs(from, a) != 0) return -1;
        return hrename(0, 0, a, name) == noErr ? 0 : -1;
    }
    if (!todir[0]) return -1;                 /* nothing lives in "/" */
    if (resolve_path(todir, &tv, &tdir, &tpar, tleaf, &tIsDir) != 0 || !tIsDir)
        return -1;
    if (tv != fv) return -1;

    if (tdir != fpar) {
        if (catmove(fv, fpar, fleaf, tdir) != noErr) return -1;
    }
    if (fleaf[0] != name[0] || memcmp(fleaf + 1, name + 1, name[0])) {
        if (hrename(fv, tdir, fleaf, name) != noErr) {
            if (tdir != fpar) catmove(fv, tdir, fleaf, fpar);   /* put it back */
            return -1;
        }
    }
    return 0;
}

int shfs_touch(const char *path) {
    HParamBlockRec pb;
    Str255 hfs;
    ShDirEnt e;
    if (procfs_is_proc(path)) return -1;
    if (is_bare_root_child(path)) return -1;
    /* "/" is the list of mounted volumes, not a directory anything can
     * be created in. unix_to_hfs() returns -1 for it and for any path
     * with no volume component, which is what `touch afile` produces
     * when the working directory is still the root -- the reported
     * "cannot touch". Say which it is rather than failing mutely. */
    if (unix_to_hfs(path, hfs) != 0) return -1;
    if (shfs_stat(path, &e) == 0) return 0;   /* exists; no mtime API worth it */
    memset(&pb, 0, sizeof(pb));
    pb.fileParam.ioNamePtr = hfs;
    return PBHCreateSync(&pb) == noErr ? 0 : -1;
}

/* Points the File Manager's default directory at `path`'s PARENT and
 * returns the leaf name.
 *
 * Retro68's fopen does not accept a full HFS pathname -- it resolves
 * against the default directory. That is why a file sitting beside the
 * application opened fine while `cat "/Some Disk/Folder/Read Us First!"`
 * reported "No such file or directory": the path was correct and fopen
 * simply could not use it. Setting the working directory with HSetVol
 * and opening the leaf works for any depth on any volume. */
/* Points the File Manager's default directory at `path`'s parent,
 * using the resolved volume and directory ID rather than a pathname,
 * and returns the leaf name.
 *
 * Retro68's fopen does not accept a full HFS pathname -- it resolves
 * against the default directory -- which is why a file beside the
 * application opened while one deeper in a volume did not. Setting the
 * directory by (vRefNum, dirID) works at any depth on any volume, and
 * unlike a pathname it cannot silently fall back to the default disk. */
static int set_dir_to_parent(const char *unixPath, char *leafOut, int cap) {
    short vref;
    long dir, parent;
    Str255 leaf;
    int isDir = 0;
    WDPBRec wd;

    if (resolve_path(unixPath, &vref, &dir, &parent, leaf, &isDir) != 0) {
        /* The file may not exist yet -- creating one is legitimate. Try
         * the parent directory on its own. */
        char parentPath[SH_PATH_MAX + 1];
        const char *slash = strrchr(unixPath, '/');
        int n;
        if (!slash || slash == unixPath) return -1;
        n = (int)(slash - unixPath);
        if (n > SH_PATH_MAX) n = SH_PATH_MAX;
        memcpy(parentPath, unixPath, (size_t)n);
        parentPath[n] = '\0';
        if (resolve_path(parentPath, &vref, &dir, NULL, NULL, NULL) != 0)
            return -1;
        parent = dir;
        {
            const char *b = slash + 1;
            int k = 0;
            while (b[k] && k < 255) { leaf[1+k] = (unsigned char)(b[k]==':'?'/':b[k]); k++; }
            leaf[0] = (unsigned char)k;
        }
    } else {
        /* resolve_path walked to the leaf itself, so its PARENT is what
         * the default directory should become. */
        if (isDir) parent = dir;
    }

    pstr_to_c(leaf, leafOut, cap);
    memset(&wd, 0, sizeof(wd));
    wd.ioNamePtr = NULL;
    wd.ioVRefNum = vref;
    wd.ioWDDirID = parent;
    return PBHSetVolSync((WDPBPtr)&wd) == noErr ? 0 : -1;
}

FILE *shfs_fopen(const char *path, const char *mode) {
    char hfs[SH_PATH_MAX + 2];
    const char *p = path;
    int n = 0;
    if (procfs_is_proc(path)) return NULL;
    /* Same rule as shfs_touch: nothing lives directly in the synthetic
     * root, and letting stdio fall back to a relative HFS path is what
     * put stray files in the application's folder. */
    if (is_bare_root_child(path)) return NULL;
    /* Point the default directory at the parent, then open the leaf.
     * See set_dir_to_parent() for why a full path will not do. */
    /* The default directory goes back afterwards: the File Manager
     * will not delete a folder that is the default directory, so
     * "rm -r" of a folder just written into failed. */
    {
        char leaf[SH_NAME_MAX + 1];
        short oldVol;
        long oldDir;
        int saved = HGetVol(NULL, &oldVol, &oldDir) == noErr;
        if (set_dir_to_parent(path, leaf, sizeof(leaf)) == 0) {
            FILE *fp = fopen(leaf, mode);
            if (saved) HSetVol(NULL, oldVol, oldDir);
            if (fp) return fp;
        } else if (saved) {
            HSetVol(NULL, oldVol, oldDir);
        }
    }
    /* Fall back to the converted full path, which works for the
     * application's own directory. */
    if (p[0] == '/') p++;
    while (*p && n < SH_PATH_MAX) {
        if (*p == '/')      hfs[n++] = ':';
        else if (*p == ':') hfs[n++] = '/';
        else                hfs[n++] = *p;
        p++;
    }
    hfs[n] = '\0';
    return fopen(hfs, mode);
}

#endif /* MAC_PORT */

/* ---- resource forks ---------------------------------------------- */

int shfs_rsrc_open(const char *path, ShRsrc *r) {
    short vref;
    long dir, parent;
    Str255 leaf;
    int isDir = 0;
    HParamBlockRec pb;

    r->open = 0;
    r->ref = 0;
    if (procfs_is_proc(path)) return -1;
    if (resolve_path(path, &vref, &dir, &parent, leaf, &isDir) != 0) return -1;
    if (isDir) return -1;                     /* folders have no forks */

    /* PBHOpenRF opens the RESOURCE fork as a plain byte stream. That is
     * deliberate: going through the Resource Manager would give typed
     * resources but would also load them into the application heap,
     * and this only needs to stream bytes out. */
    memset(&pb, 0, sizeof(pb));
    pb.ioParam.ioNamePtr = leaf;
    pb.ioParam.ioVRefNum = vref;
    pb.fileParam.ioDirID = parent;
    pb.ioParam.ioPermssn = 1;                 /* fsRdPerm */
    if (PBHOpenRFSync(&pb) != noErr) return -1;
    r->ref = pb.ioParam.ioRefNum;
    r->open = 1;
    return 0;
}

long shfs_rsrc_read(ShRsrc *r, char *buf, long n) {
    long count = n;
    OSErr err;
    if (!r->open || n <= 0) return 0;
    /* FSRead, not PBReadSync. Retro68 uses FSRead/FSClose in its own
     * runtime, so they are known to exist; PBReadSync and PBCloseSync
     * were names I assumed, and the only reason the link check passed
     * was that I had added stubs for them. FSRead also reports a short
     * read through `count`, which is exactly what is wanted at the end
     * of a fork. */
    err = FSRead(r->ref, &count, buf);
    if (err != noErr && count <= 0) return 0;
    return count;
}

void shfs_rsrc_close(ShRsrc *r) {
    if (!r->open) return;
    FSClose(r->ref);
    r->open = 0;
}

/* Opens the resource fork for writing and empties it. The file must
 * exist; make it with shfs_fopen first. */
int shfs_rsrc_create(const char *path, ShRsrc *r) {
    short vref;
    long dir, parent;
    Str255 leaf;
    int isDir = 0;
    HParamBlockRec pb;

    r->open = 0;
    r->ref = 0;
    if (procfs_is_proc(path)) return -1;
    if (resolve_path(path, &vref, &dir, &parent, leaf, &isDir) != 0) return -1;
    if (isDir) return -1;
    memset(&pb, 0, sizeof(pb));
    pb.ioParam.ioNamePtr = leaf;
    pb.ioParam.ioVRefNum = vref;
    pb.fileParam.ioDirID = parent;
    pb.ioParam.ioPermssn = 2;                 /* fsWrPerm */
    if (PBHOpenRFSync(&pb) != noErr) return -1;
    r->ref = pb.ioParam.ioRefNum;
    r->open = 1;
    if (SetEOF(r->ref, 0) != noErr) { shfs_rsrc_close(r); return -1; }
    return 0;
}

long shfs_rsrc_write(ShRsrc *r, const char *buf, long n) {
    long count = n;
    if (!r->open || n <= 0) return 0;
    if (FSWrite(r->ref, &count, buf) != noErr) return -1;
    return count;
}

/* See shellfs.h. FInfo as 16 big-endian bytes, the MacBinary order. */
int shfs_finfo(const char *path, unsigned char *b, int set) {
    short vref;
    long dir, parent;
    Str255 leaf;
    int isDir = 0;
    FInfo fi;

    if (procfs_is_proc(path)) return -1;
    if (resolve_path(path, &vref, &dir, &parent, leaf, &isDir) != 0) return -1;
    if (isDir) return -1;
    if (HGetFInfo(vref, parent, leaf, &fi) != noErr) return -1;
    if (!set) {
        unsigned long t = (unsigned long)fi.fdType, c = (unsigned long)fi.fdCreator;
        b[0] = t >> 24; b[1] = t >> 16; b[2] = t >> 8; b[3] = t;
        b[4] = c >> 24; b[5] = c >> 16; b[6] = c >> 8; b[7] = c;
        b[8] = (unsigned short)fi.fdFlags >> 8; b[9] = fi.fdFlags & 0xFF;
        b[10] = (unsigned short)fi.fdLocation.v >> 8; b[11] = fi.fdLocation.v & 0xFF;
        b[12] = (unsigned short)fi.fdLocation.h >> 8; b[13] = fi.fdLocation.h & 0xFF;
        b[14] = (unsigned short)fi.fdFldr >> 8; b[15] = fi.fdFldr & 0xFF;
        return 0;
    }
    fi.fdType    = (OSType)((unsigned long)b[0] << 24 | (unsigned long)b[1] << 16 | b[2] << 8 | b[3]);
    fi.fdCreator = (OSType)((unsigned long)b[4] << 24 | (unsigned long)b[5] << 16 | b[6] << 8 | b[7]);
    fi.fdFlags   = (unsigned short)(b[8] << 8 | b[9]);
    fi.fdLocation.v = (short)(b[10] << 8 | b[11]);
    fi.fdLocation.h = (short)(b[12] << 8 | b[13]);
    fi.fdFldr    = (short)(b[14] << 8 | b[15]);
    return HSetFInfo(vref, parent, leaf, &fi) == noErr ? 0 : -1;
}

void shfs_describe(const char *path, char *out, int cap) {
    short vref = 0;
    long dir = 0, parent = 0;
    Str255 leaf;
    int isDir = 0;
    char leafC[SH_NAME_MAX + 1];

    if (procfs_is_proc(path)) {
        snprintf(out, (size_t)cap, "%s -> synthetic /proc", path);
        return;
    }
    if (strcmp(path, "/") == 0) {
        snprintf(out, (size_t)cap, "/ -> synthetic root (volume list)");
        return;
    }
    leaf[0] = 0;
    if (resolve_path(path, &vref, &dir, &parent, leaf, &isDir) != 0) {
        snprintf(out, (size_t)cap, "%s -> NOT RESOLVED", path);
        return;
    }
    pstr_to_c(leaf, leafC, sizeof(leafC));
    snprintf(out, (size_t)cap,
             "%s\n  vRefNum %d  dirID %ld  parent %ld  leaf \"%s\"  %s",
             path, (int)vref, dir, parent, leafC,
             isDir ? "directory" : "file");
}

/* See shellfs.h. A thin wrapper so unix_to_hfs stays the single
 * implementation of the separator swap. */
int shfs_hfs_path(const char *path, unsigned char *out) {
    return unix_to_hfs(path, (unsigned char *)out);
}

/* See shellfs.h. FindFolder names the boot volume by asking where the
 * System Folder is, which is the definition of "boot" that matters. */
/* PBXGetVolInfo gives 64-bit sizes (HFS+ disks over 2 GB); PBHGetVInfo
 * caps them at 2 GB. On 68k the call is an inline trap that returns an
 * error where it does not exist. On PowerPC InterfaceLib only has it
 * from Mac OS 8.5 on, and importing it would stop the program loading
 * on older systems, so call the same 68k trap through Mixed Mode. */
#if TARGET_CPU_PPC
#include <MixedMode.h>
#include <Traps.h>
#include <Patches.h>
static OSErr xgetvolinfo(XVolumeParam *pb) {
    enum {
        kInfo = kRegisterBased
            | RESULT_SIZE(SIZE_CODE(sizeof(OSErr)))
            | REGISTER_RESULT_LOCATION(kRegisterD0)
            | REGISTER_ROUTINE_PARAMETER(1, kRegisterD0, SIZE_CODE(sizeof(long)))
            | REGISTER_ROUTINE_PARAMETER(2, kRegisterA0, SIZE_CODE(sizeof(void *)))
    };
    return (OSErr)CallOSTrapUniversalProc(GetOSTrapAddress(_HFSDispatch),
                                          kInfo, 0x12L, pb);
}
#else
static OSErr xgetvolinfo(XVolumeParam *pb) {
    return PBXGetVolInfoSync(pb);
}
#endif

int shfs_volume(int index, char *path, int cap,
                unsigned long long *total, unsigned long long *avail) {
    HParamBlockRec pb;
    XVolumeParam xp;
    Str255 name;
    int i, n = 0;

    if (!path || cap < 3 || index < 1) return -1;
    memset(&pb, 0, sizeof(pb));
    pb.volumeParam.ioNamePtr  = name;
    pb.volumeParam.ioVolIndex = index;
    if (PBHGetVInfoSync(&pb) != noErr) return -1;
    *total = (unsigned long long)(unsigned short)pb.volumeParam.ioVNmAlBlks
             * (unsigned long)pb.volumeParam.ioVAlBlkSiz;
    *avail = (unsigned long long)(unsigned short)pb.volumeParam.ioVFrBlk
             * (unsigned long)pb.volumeParam.ioVAlBlkSiz;

    memset(&xp, 0, sizeof(xp));
    xp.ioVRefNum  = pb.volumeParam.ioVRefNum;
    xp.ioVolIndex = 0;                      /* by vRefNum */
    if (xgetvolinfo(&xp) == noErr && xp.ioVTotalBytes != 0) {
        *total = xp.ioVTotalBytes;
        *avail = xp.ioVFreeBytes;
    }

    path[n++] = '/';
    for (i = 1; i <= name[0] && n < cap - 1; i++) {
        char c = (char)name[i];
        path[n++] = (c == '/') ? ':' : c;
    }
    path[n] = '\0';
    return 0;
}

int shfs_boot_volume(char *out, int cap) {
    short vref = 0;
    long  dir = 0;
    HParamBlockRec pb;
    Str255 name;
    int i, n;

    if (!out || cap < 3) return -1;
    if (mac_has_findfolder()) {
        if (FindFolder(kOnSystemDisk, kSystemFolderType, kDontCreateFolder,
                       &vref, &dir) != noErr)
            return -1;
    } else {
        /* System 6: SysEnvirons names the System Folder's working
         * directory, and PBHGetVInfo takes that as a volume reference. */
        SysEnvRec env;
        if (SysEnvirons(1, &env) != noErr) return -1;
        vref = env.sysVRefNum;
    }

    memset(&pb, 0, sizeof(pb));
    pb.volumeParam.ioNamePtr  = name;
    pb.volumeParam.ioVRefNum  = vref;
    pb.volumeParam.ioVolIndex = 0;          /* by vRefNum */
    if (PBHGetVInfoSync(&pb) != noErr) return -1;

    n = 0;
    out[n++] = '/';
    /* The same separator swap the rest of this file uses, in reverse:
     * a '/' inside an HFS name becomes ':' in a shell path. */
    for (i = 1; i <= name[0] && n < cap - 1; i++) {
        char c = (char)name[i];
        out[n++] = (c == '/') ? ':' : c;
    }
    out[n] = '\0';
    return 0;
}

/* Builds a shell path from a volume and directory ID by walking up to
 * the root, collecting folder names. The volume's own name comes out of
 * the same lookup at the root directory. */
static int build_shell_path(short vref, long dirID, char *out, int cap) {
    Str255 comp[24];
    int depth = 0, i, len = 0;
    long id = dirID;

    while (depth < 24) {
        CInfoPBRec pb;
        memset(&pb, 0, sizeof(pb));
        pb.dirInfo.ioNamePtr   = comp[depth];
        pb.dirInfo.ioVRefNum   = vref;
        pb.dirInfo.ioDrDirID   = id;
        pb.dirInfo.ioFDirIndex = -1;
        if (PBGetCatInfoSync(&pb) != noErr) return -1;
        depth++;
        if (id == 2L || pb.dirInfo.ioDrParID == 1L) break;
        id = pb.dirInfo.ioDrParID;
    }

    for (i = depth - 1; i >= 0; i--) {
        int k, n = comp[i][0];
        if (len + n + 2 > cap) return -1;
        out[len++] = '/';
        /* The same separator swap the rest of this file uses. */
        for (k = 1; k <= n; k++) {
            char c = (char)comp[i][k];
            out[len++] = (c == '/') ? ':' : c;
        }
    }
    if (len == 0 || len >= cap) return -1;
    out[len] = '\0';
    return 0;
}

/* See shellfs.h. */
int shfs_app_folder(char *out, int cap) {
    ProcessSerialNumber psn;
    ProcessInfoRec      info;
    FSSpec              spec;

    if (!out || cap < 4) return -1;
    if (!mac_has_procmgr()) {
        /* System 6: ask the File Manager where the open application
         * file lives. */
        FCBPBRec fcb;
        memset(&fcb, 0, sizeof(fcb));
        fcb.ioRefNum = LMGetCurApRefNum();
        if (PBGetFCBInfoSync(&fcb) != noErr) return -1;
        return build_shell_path(fcb.ioFCBVRefNum, fcb.ioFCBParID, out, cap);
    }
    GetCurrentProcess(&psn);
    memset(&info, 0, sizeof(info));
    info.processInfoLength = sizeof(info);
    info.processAppSpec    = &spec;
    if (GetProcessInformation(&psn, &info) != noErr) return -1;
    return build_shell_path(spec.vRefNum, spec.parID, out, cap);
}

/* See shellfs.h. */
int shfs_prefs_folder(char *out, int cap) {
    short vref;
    long  dir;

    if (!out || cap < 4) return -1;
    if (FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder,
                   &vref, &dir) != noErr)
        return -1;
    return build_shell_path(vref, dir, out, cap);
}

/* See shellfs.h. */
int shfs_trash(const char *path) {
    short  vref, tvref;
    long   dirID, parent, tdir;
    Str255 leaf;
    int    isDir = 0;
    CMovePBRec  mv;
    HParamBlockRec rn;
    int attempt;

    if (procfs_is_proc(path)) return -1;
    if (resolve_path(path, &vref, &dirID, &parent, leaf, &isDir) != 0)
        return -1;

    /* The Trash ON THIS FILE'S VOLUME. FindFolder takes a volume
     * reference as its first argument, so passing the file's own gets
     * the right one -- kOnSystemDisk would send everything to the
     * startup disk's Trash, and a cross-volume move is not possible
     * anyway. Created if absent, which happens on a freshly formatted
     * disk. */
    if (FindFolder(vref, kTrashFolderType, kCreateFolder, &tvref, &tdir) != noErr)
        return -1;
    if (tvref != vref) return -1;           /* cannot move across volumes */

    /* CatMove, not rename: the name is unchanged and the DIRECTORY is
     * what moves. PBHRename would rename it in place. */
    memset(&mv, 0, sizeof(mv));
    mv.ioNamePtr    = leaf;
    mv.ioVRefNum    = vref;
    mv.ioDirID      = parent;
    mv.ioNewDirID   = tdir;
    mv.ioNewName    = 0;                    /* keep the name */
    if (PBCatMoveSync(&mv) == noErr) return 0;

    /* Something of that name is already in the Trash. The Finder
     * appends a number in this situation and so does this -- failing
     * would leave the user unable to delete a file twice, which is a
     * thing people do. */
    for (attempt = 1; attempt <= 99; attempt++) {
        Str255 alt;
        char   suffix[8];
        int    n = leaf[0], k, sl;

        sprintf(suffix, " %d", attempt);
        sl = (int)strlen(suffix);
        if (n + sl > 31) n = 31 - sl;       /* HFS names are 31 bytes */
        for (k = 1; k <= n; k++) alt[k] = leaf[k];
        for (k = 0; k < sl; k++) alt[n + 1 + k] = (unsigned char)suffix[k];
        alt[0] = (unsigned char)(n + sl);

        memset(&rn, 0, sizeof(rn));
        rn.fileParam.ioNamePtr = leaf;
        rn.fileParam.ioVRefNum = vref;
        rn.fileParam.ioDirID   = parent;
        rn.ioParam.ioMisc      = (Ptr)alt;
        if (PBHRenameSync(&rn) != noErr) return -1;

        memset(&mv, 0, sizeof(mv));
        mv.ioNamePtr  = alt;
        mv.ioVRefNum  = vref;
        mv.ioDirID    = parent;
        mv.ioNewDirID = tdir;
        mv.ioNewName  = 0;
        if (PBCatMoveSync(&mv) == noErr) return 0;

        /* Put the name back before trying the next one, so a failure
         * does not leave the file renamed where it sits. */
        memset(&rn, 0, sizeof(rn));
        rn.fileParam.ioNamePtr = alt;
        rn.fileParam.ioVRefNum = vref;
        rn.fileParam.ioDirID   = parent;
        rn.ioParam.ioMisc      = (Ptr)leaf;
        if (PBHRenameSync(&rn) != noErr) return -1;
    }
    return -1;
}
