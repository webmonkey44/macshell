/*
 * shellfs_posix.c -- filesystem backend for the Unix build, and the one
 * used when testing the shell on a development machine.
 *
 * There is no Windows path here any more. macshell is not built for
 * Windows: that platform already has cmd, PowerShell and WSL, so a
 * Unix shell emulator adds nothing, whereas Classic Mac OS has no
 * shell at all and is the reason this exists. The _WIN32 branch that
 * used to sit here was dead weight -- and it was the source of a real
 * build failure, since nothing exercised it.
 *
 * It also hosts the synthetic /proc overlay, because /proc has to be
 * visible to opendir/stat before the real filesystem is consulted --
 * on Classic Mac OS there is no /proc to fall through to, and on a
 * Linux host we deliberately shadow the real one so the shell shows
 * ITS OWN process view rather than the host's. That keeps behaviour
 * identical everywhere, which is the whole point of the exercise.
 */

#include "shellfs.h"
#include "procfs.h"
#include <string.h>
#include <stdlib.h>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <dirent.h>
#include <utime.h>
#define mkdir(p) mkdir(p, 0777)

int shfs_getcwd(char *buf, int len) {
    return getcwd(buf, (size_t)len) ? 0 : -1;
}

int shfs_chdir(const char *path) {
    if (procfs_is_proc(path)) {
        /* /proc is synthetic but must still be a valid cwd */
        return procfs_stat(path, NULL) == 0 ? 0 : -1;
    }
    return chdir(path);
}

int shfs_opendir(const char *path, ShDir *d) {
    memset(d, 0, sizeof(*d));
    strncpy(d->path, path, SH_PATH_MAX);
    d->path[SH_PATH_MAX] = '\0';
    if (procfs_is_proc(path)) {
        d->virt = 1;
        d->index = 0;
        return procfs_opendir(path) ? 0 : -1;
    }
    d->impl = (void *)opendir(path);
    return d->impl ? 0 : -1;
}

int shfs_readdir(ShDir *d, ShDirEnt *e) {
    if (d->virt) return procfs_readdir(d->path, d->index++, e);
    /* Match the Mac backend: /proc is synthetic, so it must be
     * announced explicitly or `ls /` never shows it. */
    if (strcmp(d->path, "/") == 0 && d->index++ == 0) {
        memset(e, 0, sizeof(*e));
        strcpy(e->name, "proc");
        e->isDir = 1;
        return 1;
    }
    {
        struct dirent *de = readdir((DIR *)d->impl);
        char full[SH_PATH_MAX + SH_NAME_MAX + 2];
        struct stat st;
        if (!de) return 0;
        strncpy(e->name, de->d_name, SH_NAME_MAX);
        e->name[SH_NAME_MAX] = '\0';
        snprintf(full, sizeof(full), "%s/%s", d->path, e->name);
        if (stat(full, &st) == 0) {
            e->isDir = S_ISDIR(st.st_mode) ? 1 : 0;
            e->size  = (long)st.st_size;
            e->rsize = 0;   /* no resource forks on this filesystem */
            e->mtime = (unsigned long)st.st_mtime;
        } else {
            e->isDir = 0; e->size = 0; e->mtime = 0;
        }
        return 1;
    }
}

void shfs_closedir(ShDir *d) {
    if (d->virt || !d->impl) return;
    closedir((DIR *)d->impl);
    d->impl = NULL;
}

int shfs_stat(const char *path, ShDirEnt *e) {
    if (procfs_is_proc(path)) return procfs_stat(path, e);
    {
        /* Plain stat() and S_IFDIR, which BOTH mingw and POSIX provide.
         * The underscore-prefixed _stat/_S_IFDIR spellings are a
         * Microsoft-CRT habit that mingw does not require, and using
         * them bought nothing except a build failure. */
        struct stat st;
        if (stat(path, &st) != 0) return -1;
        e->isDir = (st.st_mode & S_IFDIR) ? 1 : 0;
        e->size  = (long)st.st_size;
        e->rsize = 0;   /* no resource forks on this filesystem */
        e->mtime = (unsigned long)st.st_mtime;
    }
    {   /* basename, for callers that print it */
        const char *b = strrchr(path, '/');
        strncpy(e->name, b ? b + 1 : path, SH_NAME_MAX);
        e->name[SH_NAME_MAX] = '\0';
    }
    return 0;
}

int shfs_mkdir(const char *path)  { return procfs_is_proc(path) ? -1 : mkdir(path); }
int shfs_rmdir(const char *path)  { return procfs_is_proc(path) ? -1 : rmdir(path); }
int shfs_unlink(const char *path) { return procfs_is_proc(path) ? -1 : unlink(path); }

/* No lock bit here: no write permission for anyone stands in for it. */
int shfs_lock(const char *path, int op) {
    struct stat st;
    if (procfs_is_proc(path) || stat(path, &st) != 0) return -1;
    if (op < 0) return (st.st_mode & 0222) ? 0 : 1;
    if (chmod(path, op ? (st.st_mode & ~0222) : (st.st_mode | 0200)) != 0)
        return -1;
    return op;
}

int shfs_rename(const char *from, const char *to) {
    if (procfs_is_proc(from) || procfs_is_proc(to)) return -1;
    return rename(from, to);
}

int shfs_touch(const char *path) {
    FILE *fp;
    if (procfs_is_proc(path)) return -1;
    {   /* existing file: bump mtime, as touch(1) does */
        struct stat st;
        if (stat(path, &st) == 0) return utime(path, NULL);
    }
    fp = fopen(path, "ab");
    if (!fp) return -1;
    fclose(fp);
    return 0;
}

FILE *shfs_fopen(const char *path, const char *mode) {
    if (procfs_is_proc(path)) return NULL;   /* procfs_read() handles these */
    return fopen(path, mode);
}

/* No resource forks on a host filesystem. Failing here is correct:
 * silently handing back the data fork would make `cat --resourcefork`
 * look like it worked when it had done something else entirely. */
int  shfs_rsrc_open(const char *path, ShRsrc *r) {
    (void)path;
    r->open = 0; r->ref = 0;
    return -1;
}
long shfs_rsrc_read(ShRsrc *r, char *buf, long n) { (void)r;(void)buf;(void)n; return 0; }
void shfs_rsrc_close(ShRsrc *r) { r->open = 0; }

void shfs_describe(const char *path, char *out, int cap) {
    ShDirEnt e;
    if (procfs_is_proc(path)) {
        snprintf(out, (size_t)cap, "%s -> synthetic /proc", path);
        return;
    }
    if (shfs_stat(path, &e) != 0) {
        snprintf(out, (size_t)cap, "%s -> NOT RESOLVED", path);
        return;
    }
    snprintf(out, (size_t)cap, "%s\n  %s  size %ld  (host backend)",
             path, e.isDir ? "directory" : "file", e.size);
}

/* No HFS here. Saying so beats returning a path shaped like one. */
int shfs_hfs_path(const char *path, unsigned char *out) {
    (void)path; (void)out;
    return -1;
}

/* There is no "boot volume" here in the sense this shell means: the
 * desktop builds have one ordinary filesystem rooted at "/", not a list
 * of mounted Macintosh disks. Answering "/" would compose a default
 * PATH of "/Applications" and "/Apple Extras", which exist on neither
 * Linux nor Windows -- so this declines, and macshellrc says plainly
 * that the disk could not be identified. */
/* One volume: the file system holding "/". */
int shfs_volume(int index, char *path, int cap,
                unsigned long long *total, unsigned long long *avail) {
    struct statvfs v;
    if (index != 1 || cap < 2 || statvfs("/", &v) != 0) return -1;
    *total = (unsigned long long)v.f_blocks * v.f_frsize;
    *avail = (unsigned long long)v.f_bavail * v.f_frsize;
    strcpy(path, "/");
    return 0;
}

int shfs_boot_volume(char *out, int cap) {
    (void)out; (void)cap;
    return -1;
}

/* No Process Manager here, and no synthetic root to be tripped by: a
 * bare relative name already resolves the way callers expect. */
int shfs_app_folder(char *out, int cap) {
    (void)out; (void)cap;
    return -1;
}

/* No Preferences folder either: callers keep their files where they are. */
int shfs_prefs_folder(char *out, int cap) {
    (void)out; (void)cap;
    return -1;
}

/* No resource forks or Finder info on this host. */
int shfs_rsrc_create(const char *path, ShRsrc *r) {
    (void)path;
    r->open = 0;
    return -1;
}

long shfs_rsrc_write(ShRsrc *r, const char *buf, long n) {
    (void)r; (void)buf; (void)n;
    return -1;
}

int shfs_finfo(const char *path, unsigned char *b, int set) {
    (void)path; (void)b; (void)set;
    return -1;
}

/* readdir here is not upset by deleting the entry just read. */
void shfs_readdir_removed(ShDir *d) { (void)d; }

/* No Trash here. Declining is better than deleting and calling it a
 * move -- the caller decides what to do about it. */
int shfs_trash(const char *path) {
    (void)path;
    return -1;
}
