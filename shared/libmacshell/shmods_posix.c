/*
 * shmods_posix.c -- see shmods.h. The desktop half.
 *
 * There are no Macintosh system extensions on a Linux or Windows
 * machine. Listing the host's kernel modules instead would look like
 * success while testing nothing about the Folder Manager path that
 * matters, so this reports nothing and `lsmod` says as much.
 */

#include "shmods.h"

int shmods_next(long *iter, ShModInfo *out, int includeInactive) {
    (void)iter; (void)out; (void)includeInactive;
    return 0;
}
