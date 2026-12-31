/*
 * posixfs.c -- stat() and access() over the shell's filesystem layer.
 *
 * Separate from nanocompat.c on purpose. These need <sys/stat.h> and
 * <unistd.h>, and pulling those into nanocompat.c dragged its own
 * declarations into a fight with them. One file that includes the
 * POSIX headers and one that does not is simpler than a file that
 * tries to be both.
 *
 * Implemented over shfs_stat so the project has ONE path-resolution
 * implementation rather than two that can disagree -- the last thing
 * this port needs is stat() and the shell walking HFS differently.
 */

/* The real newlib headers, named explicitly and in dependency order.
 *
 * <sys/types.h> FIRST: it supplies mode_t, uid_t and off_t, which the
 * others use and do not fetch for themselves. Omitting it produced
 * "unknown type name mode_t" in this very file.
 *
 * A comment here once said "by NAME, not <sys/stat.h>" while the line
 * below it included <sys/stat.h> -- an edit changed the code and left
 * the warning that explained why it was wrong. Both now agree: these
 * are deliberate, ordered includes of the toolchain's own headers, and
 * nothing here depends on a shim being found first.
 *
 * THIS FILE IS BUILT WITHOUT posix/ ON ITS INCLUDE PATH -- see the
 * CMakeLists. It implements stat(), so it needs the toolchain's real
 * struct stat, and a shim standing in front of <sys/stat.h> is
 * precisely what it must not see. Believing the shim was "harmless
 * on the way past" cost three build rounds. */
#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <string.h>

#include "shellfs.h"

/* st_mode carries the directory/regular distinction and a fixed
 * read-write permission set. HFS has no owner and no mode, so anything
 * finer would be invention.
 *
 * st_dev and st_ino stay ZERO deliberately. nano compares them to
 * detect a file changing underneath it between open and save; zero on
 * both sides makes that check a quiet no-op rather than a false alarm
 * on every write. */
int stat(const char *path, struct stat *buf) {
    ShDirEnt e;
    if (!path || !buf) return -1;
    if (shfs_stat(path, &e) != 0) return -1;
    memset(buf, 0, sizeof(*buf));
    buf->st_mode  = (unsigned int)((e.isDir ? S_IFDIR : S_IFREG) |
                                   S_IRUSR | S_IWUSR |
                                   S_IRGRP | S_IWGRP |
                                   S_IROTH | S_IWOTH);
    buf->st_size  = (long)e.size;
    buf->st_mtime = e.mtime;
    buf->st_atime = e.mtime;
    buf->st_ctime = e.mtime;
    buf->st_nlink = 1;
    return 0;
}

/* HFS aliases are resolved by the Finder, not the File Manager, and
 * nothing here follows them -- so lstat and stat agree and nano's
 * symlink handling never triggers. */
int lstat(const char *path, struct stat *buf) { return stat(path, buf); }

int fstat(int fd, struct stat *buf) {
    (void)fd;
    if (buf) memset(buf, 0, sizeof(*buf));
    return -1;                  /* no descriptor table to consult */
}

/* Existence is the only question this filesystem can answer, and on
 * Classic Mac OS "can I write this file" genuinely does reduce to
 * "does it exist and is the disk unlocked". */
int access(const char *path, int mode) {
    ShDirEnt e;
    (void)mode;
    if (!path) return -1;
    return shfs_stat(path, &e) == 0 ? 0 : -1;
}

/* Nothing to change. Succeeding is kinder than failing every save for
 * a permission model that does not exist. */
int chmod(const char *path, mode_t mode) { (void)path; (void)mode; return 0; }

/* access() lives here rather than in unistd.h's shim for the same
 * reason: no dependence on include order. */
#ifndef F_OK
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#endif

/* See macstat.h: HFS does keep file dates, so this is implementable --
 * it simply is not implemented. Reporting failure lets nano say the
 * timestamps were not preserved rather than believe they were. */
int utimensat(int dirfd, const char *path, const struct timespec times[2], int flags) {
    (void)dirfd; (void)path; (void)times; (void)flags;
    return -1;
}

int futimens(int fd, const struct timespec times[2]) {
    (void)fd; (void)times;
    return -1;
}

/* Defined here rather than in nanocompat.c so the return type comes
 * from newlib's own <unistd.h> -- it declares these as uid_t, which is
 * `unsigned short`, and an int-returning definition is a hard error.
 * There is one user on a Macintosh and no privilege model, so zero is
 * both the honest and the only answer. */
uid_t geteuid(void) { return 0; }
uid_t getuid(void)  { return 0; }
