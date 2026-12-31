/*
 * dirent.h -- shadowing Retro68's, which is a bare
 *     #error "<dirent.h> not supported"
 *
 * There is no POSIX directory interface on Classic Mac OS; directories
 * are walked with PBGetCatInfo. nano's definitions.h includes this
 * header unconditionally, even when the file browser is switched off,
 * so the declarations have to exist regardless.
 *
 * opendir, readdir and closedir ARE implemented, in posixdir.c, over
 * the shell's filesystem layer. An earlier version of this header left
 * them deliberately unimplemented on the reasoning that ENABLE_BROWSER
 * is off and nothing would call them; the linker showed otherwise --
 * files.c reaches them from TAB COMPLETION, which is on. That was the
 * right way to find out, and it is why the rest below is still left
 * unimplemented: if something does call rewinddir or seekdir, a link
 * error naming the caller beats a stub that silently reports every
 * folder as empty.
 */
#pragma once
#include "mactypes_compat.h"

#define NAME_MAX 63

struct dirent {
    ino_t d_ino;
    char  d_name[NAME_MAX + 1];
};

typedef struct __dirstream DIR;

DIR           *opendir(const char *name);
struct dirent *readdir(DIR *d);
int            closedir(DIR *d);
void           rewinddir(DIR *d);
long           telldir(DIR *d);
void           seekdir(DIR *d, long pos);
int            dirfd(DIR *d);
