/*
 * sys/stat.h -- newlib's, plus the prototypes it leaves to the port.
 *
 * newlib supplies struct stat, the permission bits and the S_IS*
 * macros; it leaves stat(), lstat() and friends to whatever platform
 * layer a port provides. macstat.h declares those, posixfs.c
 * implements them over HFS.
 */
#pragma once
#include_next <sys/stat.h>
#include "../macstat.h"
