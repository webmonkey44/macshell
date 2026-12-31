/*
 * macarc_test.c -- runs macarc.c and macbin.c on Unix with stand-in
 * file calls that keep a resource fork in "NAME.rsrc" and the Finder
 * info in "NAME.finfo", so tests can check both forks.
 *
 *   macarc_test COMMAND ARGS...   (binhex, unbinhex, unsit, macbin, unbin)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/stat.h>
#include "shell.h"
#include "commands.h"
#include "shellfs.h"

static char gCwd[SH_PATH_MAX + 1];
static FILE *gR[8];

const char *sh_cwd(void) { return gCwd; }

void sh_resolve(const char *in, char *out, int cap)
{
    if (in[0] == '/') snprintf(out, cap, "%s", in);
    else snprintf(out, cap, "%s/%s", gCwd, in);
}

void sh_out(const char *s) { printf("%s\n", s); }

void sh_outf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

FILE *shfs_fopen(const char *path, const char *mode) { return fopen(path, mode); }

static long fsize(const char *p)
{
    struct stat st;
    return stat(p, &st) ? -1 : (long)st.st_size;
}

int shfs_stat(const char *path, ShDirEnt *e)
{
    struct stat st;
    char r[SH_PATH_MAX + 8];
    if (stat(path, &st)) return -1;
    memset(e, 0, sizeof *e);
    e->isDir = S_ISDIR(st.st_mode);
    e->size = (long)st.st_size;
    snprintf(r, sizeof r, "%s.rsrc", path);
    e->rsize = fsize(r) < 0 ? 0 : fsize(r);
    e->mtime = (unsigned long)st.st_mtime;
    return 0;
}

int shfs_mkdir(const char *path) { return mkdir(path, 0777); }

int shfs_rsrc_open(const char *path, ShRsrc *r)
{
    char p[SH_PATH_MAX + 8];
    snprintf(p, sizeof p, "%s.rsrc", path);
    gR[0] = fopen(p, "rb");
    r->ref = 0;
    r->open = gR[0] != NULL;
    return r->open ? 0 : -1;
}

long shfs_rsrc_read(ShRsrc *r, char *buf, long n) { return (long)fread(buf, 1, (size_t)n, gR[r->ref]); }

void shfs_rsrc_close(ShRsrc *r)
{
    if (r->open) fclose(gR[r->ref]);
    r->open = 0;
}

int shfs_rsrc_create(const char *path, ShRsrc *r)
{
    char p[SH_PATH_MAX + 8];
    snprintf(p, sizeof p, "%s.rsrc", path);
    gR[1] = fopen(p, "wb");
    r->ref = 1;
    r->open = gR[1] != NULL;
    return r->open ? 0 : -1;
}

long shfs_rsrc_write(ShRsrc *r, const char *buf, long n)
{
    return (long)fwrite(buf, 1, (size_t)n, gR[r->ref]);
}

int shfs_finfo(const char *path, unsigned char *b, int set)
{
    char p[SH_PATH_MAX + 8];
    FILE *f;
    int ok;
    snprintf(p, sizeof p, "%s.finfo", path);
    f = fopen(p, set ? "wb" : "rb");
    if (!f) return -1;
    ok = set ? fwrite(b, 1, 16, f) == 16 : fread(b, 1, 16, f) == 16;
    fclose(f);
    return ok ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (!getcwd(gCwd, sizeof gCwd) || argc < 2) return 2;
    argv++, argc--;
    if (!strcmp(argv[0], "binhex"))   return do_binhex(argc, argv);
    if (!strcmp(argv[0], "unbinhex")) return do_unbinhex(argc, argv);
    if (!strcmp(argv[0], "unsit"))    return do_unsit(argc, argv);
    if (!strcmp(argv[0], "macbin"))   return do_macbin(argc, argv);
    if (!strcmp(argv[0], "unbin"))    return do_unbin(argc, argv);
    return 2;
}
