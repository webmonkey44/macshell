/*
 * unistd.h -- EXTENDS the toolchain's; see sys/stat.h for why that is
 * different from shadowing it.
 *
 * Retro68's exists but omits the access() mode constants, which nano
 * uses to decide whether a file is writable.
 */
#pragma once

#include_next <unistd.h>

#include "mactypes_compat.h"

/* access() modes. Every file on an HFS volume is readable and
 * writable as far as this port is concerned -- there are no
 * permission bits to consult -- so access() answers by existence
 * alone. That is honest for the filesystem rather than a stub: on
 * Classic Mac OS, "can I write this file" really is "does it exist
 * and is the disk not locked". */
#ifndef F_OK
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#endif

#ifndef NANOCOMPAT_HAVE_REAL_ACCESS
int access(const char *path, int mode);
#endif

/* newlib's <unistd.h> does not declare dup2 at all -- there are no
 * descriptors to duplicate in a freestanding libc. nano references it
 * on a path it cannot reach here (see nanocompat.c); declaring it
 * keeps that reference from becoming an implicit int-returning one. */
int dup2(int oldfd, int newfd);
