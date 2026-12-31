/*
 * macstat.h -- the few things newlib's <sys/stat.h> does NOT provide.
 *
 * THIS FILE USED TO BE MUCH LARGER, and most of it was wrong.
 *
 * It defined `struct stat`, the S_I* permission bits, S_ISDIR and
 * struct timespec, on the assumption that Retro68's <sys/stat.h>
 * declares stat() without defining what it fills in. Reading newlib's
 * actual header disproved every part of that: it supplies struct stat
 * -- including the st_atim/st_mtim timespec members -- along with the
 * permission bits and the classification macros. Duplicating them was
 * the collision, not the cure.
 *
 * What newlib genuinely omits is the PROTOTYPES for stat, lstat, fstat
 * and chmod, because they are provided by whichever platform layer a
 * newlib port supplies. Here, that layer is posixfs.c. So this file is
 * now only those declarations.
 *
 * The lesson, recorded because it cost several rounds: the earlier
 * version was written against a toolchain simulation I had invented
 * from error messages. It agreed with my assumptions because it was
 * built from them. tools/reference/toolchain-headers holds the real
 * newlib headers now, and tools/check-nano-headers.sh compiles against
 * those.
 */
#ifndef BSD2MAC_MACSTAT_H
#define BSD2MAC_MACSTAT_H

#include "mactypes_compat.h"

/* The platform layer newlib expects a port to supply. Implemented in
 * posixfs.c over the shell's HFS filesystem layer. */
int    stat(const char *path, struct stat *buf);
int    lstat(const char *path, struct stat *buf);
int    fstat(int fd, struct stat *buf);
int    chmod(const char *path, mode_t mode);
mode_t umask(mode_t mask);

/* Setting file times, for nano's backup handling.
 *
 * HFS does record modification and creation dates, so this is a real
 * operation rather than a meaningless one -- it simply is not
 * implemented, and returns -1 to say so. nano then reports that
 * timestamps were not preserved and carries on; the backup is still
 * written. Returning success would claim work that never happened. */
int utimensat(int dirfd, const char *path, const struct timespec times[2], int flags);
int futimens(int fd, const struct timespec times[2]);

#ifndef AT_FDCWD
#define AT_FDCWD (-100)
#define AT_SYMLINK_NOFOLLOW 0x100
#endif

#ifndef UTIME_NOW
#define UTIME_NOW  (-1L)
#define UTIME_OMIT (-2L)
#endif

#endif /* BSD2MAC_MACSTAT_H */
