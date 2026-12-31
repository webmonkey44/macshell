/*
 * shellfs.h -- the small filesystem surface the shell needs.
 *
 * Two implementations sit behind this:
 *
 *   shellfs_posix.c   opendir/stat/unlink -- used by the Unix and
 *                     Windows builds, and the one that can actually be
 *                     tested on a development machine
 *   shellfs_mac.c     Classic Mac OS File Manager (PBHGetCatInfo,
 *                     HDelete, HRename ...) for the Retro68 builds
 *
 * Keeping the surface this narrow is deliberate. Everything above it --
 * the parser, the command table, globbing, /proc -- is written once and
 * is identical on every platform, so a bug fixed in `ls` is fixed
 * everywhere.
 *
 * MEMORY: no allocation anywhere in this interface. Directory reads
 * fill a caller-owned ShDirEnt, and the handle is a caller-owned
 * ShDir. On a Mac running in a few hundred K that matters more than
 * the convenience of returning malloc'd lists.
 */
#pragma once

#include <stdio.h>

#define SH_NAME_MAX  63
#define SH_PATH_MAX  255

typedef struct {
    char          name[SH_NAME_MAX + 1];
    long          size;       /* the DATA fork, which is what POSIX means */
    /* The RESOURCE fork, separately.
     *
     * A Macintosh application keeps its code here and leaves the data
     * fork empty, so reporting `size` alone showed every application,
     * font and extension as 0 bytes. The two are kept apart rather than
     * summed in the filesystem layer because callers want different
     * answers: `ls` shows the total, the way the Finder does, while
     * stat() must keep the POSIX meaning or a program reading a file
     * would be told to expect bytes that are not in the fork it is
     * reading. */
    long          rsize;
    int           isDir;
    unsigned long mtime;      /* seconds, platform epoch */
} ShDirEnt;

/* Opaque to callers; sized to hold either backend's state. */
typedef struct {
    void *impl;
    long  index;              /* Mac backend walks by index */
    char  path[SH_PATH_MAX + 1];
    int   virt;               /* iterating a synthetic /proc directory */
} ShDir;

/* All return 0 on success and -1 on failure unless stated. */
int  shfs_getcwd(char *buf, int len);
int  shfs_chdir(const char *path);
int  shfs_opendir(const char *path, ShDir *d);
int  shfs_readdir(ShDir *d, ShDirEnt *e);      /* 1 = entry, 0 = end */
void shfs_closedir(ShDir *d);
/* Call after deleting the entry shfs_readdir just returned, or the
 * Mac backend skips the one after it. */
void shfs_readdir_removed(ShDir *d);
int  shfs_stat(const char *path, ShDirEnt *e);
int  shfs_mkdir(const char *path);
int  shfs_rmdir(const char *path);
int  shfs_unlink(const char *path);
/* The Finder's "Locked" box (the file's lock bit). op 1 locks, 0
 * unlocks, -1 only asks. Returns 1 locked, 0 unlocked, -1 on error. A
 * locked file cannot be deleted, renamed or written. */
int  shfs_lock(const char *path, int op);

/* Moves a file to the Trash instead of deleting it.
 *
 * THE TRASH IS NOT A FILESYSTEM FEATURE on Classic Mac OS -- it is a
 * Finder convention. Emptying it is when the Finder calls the same
 * delete shfs_unlink does, so "move to Trash" means exactly: rename the
 * item into a particular folder. Nothing is deferred or reference
 * counted; the file is simply somewhere else.
 *
 * PER VOLUME, necessarily. Every mounted disk has its own Trash and
 * nothing can be moved across volumes, so the file goes to the Trash on
 * the disk it already lives on -- not the startup disk's.
 *
 * Returns 0 on success, -1 if there is no Trash to move it to or the
 * move failed. A caller that wants deletion regardless should fall back
 * to shfs_unlink and say which it did. */
int  shfs_trash(const char *path);
int  shfs_rename(const char *from, const char *to);

/* Converts a shell path into the platform's own form, for the rare
 * caller that must hand a path to something outside this interface --
 * launching an application with a document, for instance, needs an
 * FSSpec and FSMakeFSSpec wants an HFS path.
 *
 * EXPORTED so there is still exactly ONE path conversion. Copying the
 * separator swap into a second file is how the two would eventually
 * disagree. `out` must have room for 256 bytes; the result is a Pascal
 * string. Returns 0 on success, -1 where the platform has no such
 * notion. */
int  shfs_hfs_path(const char *path, unsigned char *out);

/* The boot volume as a shell path, e.g. "/Macintosh HD". Needed to
 * write a default $PATH that names real folders on THIS machine --
 * every Macintosh calls its disk something different, so a hard-coded
 * default would be wrong everywhere but the machine it was written on.
 * Returns 0 on success. */
int  shfs_boot_volume(char *out, int cap);

/* Mounted volume number `index` (1, 2, ...): its shell path ("/Disk")
 * and size and free space in bytes. Returns 0, or -1 past the last one.
 * For df. */
int  shfs_volume(int index, char *path, int cap,
                 unsigned long long *total, unsigned long long *avail);

/* The folder this application is in, as a shell path.
 *
 * Needed because a BARE relative name and a RESOLVED one behave
 * differently here, and only one of them works. shfs_fopen("x") falls
 * through to the File Manager's default directory -- the application's
 * folder -- and succeeds. But anything that calls sh_resolve() first,
 * script_run() included, turns "x" into "/x" while the working
 * directory is still the synthetic root, and "/x" is rejected: nothing
 * lives directly in the volume list. A file could therefore be created
 * and read by one route and be invisible to the other. This gives an
 * absolute path that both routes accept.
 *
 * Returns 0 on success. */
int  shfs_app_folder(char *out, int cap);

/* The System Folder's Preferences folder, as a shell path; made if it
 * is missing. For files an application must write when its own folder
 * is read-only, as on a CD. Returns 0 on success. */
int  shfs_prefs_folder(char *out, int cap);
int  shfs_touch(const char *path);

/* Files are read and written through stdio, which Retro68 provides, so
 * cat/cp/grep/head need no second implementation. Returns NULL on
 * failure. */
FILE *shfs_fopen(const char *path, const char *mode);

/* fgets() that also ends a line at a bare CR. Mac text files (SimpleText,
 * the SSH log) end lines with CR, Unix ones with LF, DOS ones with CRLF;
 * plain fgets() saw a CR file as one long line. The line comes back
 * ending in '\n' whatever ended it, as fgets() would give it. */
static inline char *shfs_fgets(char *buf, int cap, FILE *fp)
{
    int n = 0, c;

    if (cap < 2) return NULL;
    while (n < cap - 1 && (c = getc(fp)) != EOF) {
        if (c == '\r') {
            int d = getc(fp);
            if (d != '\n' && d != EOF) ungetc(d, fp);
            c = '\n';
        }
        buf[n++] = (char)c;
        if (c == '\n') break;
    }
    if (n == 0) return NULL;
    buf[n] = '\0';
    return buf;
}

/* ---- resource forks -------------------------------------------------
 *
 * A Macintosh file has two forks. stdio opens the DATA fork, which is
 * why `cat` shows nothing for a document whose text lives in the
 * RESOURCE fork -- and many older read-me files are exactly that.
 *
 * These read the other one. It is a separate API rather than a mode
 * flag on shfs_fopen() because the resource fork cannot be reached
 * through stdio at all; it needs the File Manager directly.
 *
 * On a host without resource forks the open fails and says so, which
 * is the honest answer rather than silently returning the data fork.
 */
typedef struct {
    short ref;      /* File Manager path reference */
    int   open;
} ShRsrc;

int  shfs_rsrc_open(const char *path, ShRsrc *r);
long shfs_rsrc_read(ShRsrc *r, char *buf, long n);   /* bytes, 0 at end */
void shfs_rsrc_close(ShRsrc *r);

/* Writing a resource fork: open (the file must exist; the fork is
 * emptied), write, close with shfs_rsrc_close. Fail where there are
 * no forks. */
int  shfs_rsrc_create(const char *path, ShRsrc *r);
long shfs_rsrc_write(ShRsrc *r, const char *buf, long n);  /* -1 on error */

/* Finder info as 16 bytes in MacBinary order: type, creator, flags,
 * location v and h, folder. set 0 reads into b, set 1 writes from b.
 * Fails where there is no Finder. */
int  shfs_finfo(const char *path, unsigned char *b, int set);

/* Diagnostic: reports how a path was resolved -- the volume, the
 * directory ID and the leaf. Exists because a wrong listing looks
 * identical whatever the cause, and guessing at the File Manager from
 * a description has already cost several attempts. Writes at most
 * `cap` bytes of human-readable text into `out`. */
void shfs_describe(const char *path, char *out, int cap);
