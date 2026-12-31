/*
 * sftp.c -- SFTP version 3 (draft-ietf-secsh-filexfer-02), the
 * protocol of OpenSSH's sftp and of scp since OpenSSH 9.
 *
 * Memory stays fixed whatever the file size. A write's data is
 * written to the file as it arrives, so a request bigger than the
 * channel window is never held whole. A read's reply is sent from the
 * file in CHUNK pieces as it goes out, again never held whole: full
 * replies (up to READMAX), as libssh2 needs them, in 4 KB of memory.
 *
 * A file's resource fork is NAME/..namedfork/rsrc, as on Mac OS X
 * (read only). Names are MacRoman on the Mac and UTF-8 on the wire.
 */
#include <stdio.h>
#include <string.h>
#include "sftp.h"
#include "sshd.h"
#include "shellfs.h"

#include "commands.h"
int sshd_name_to_utf8(char *out, int cap, const char *in);
void sshd_name_from_utf8(char *out, int cap, const char *in, int n);

#define READMAX  32768
#define CHUNK    4096
#define HANDLES  4
#define OUTCAP   4400

enum {
    FXP_INIT = 1, FXP_VERSION, FXP_OPEN, FXP_CLOSE, FXP_READ, FXP_WRITE,
    FXP_LSTAT, FXP_FSTAT, FXP_SETSTAT, FXP_FSETSTAT, FXP_OPENDIR,
    FXP_READDIR, FXP_REMOVE, FXP_MKDIR, FXP_RMDIR, FXP_REALPATH,
    FXP_STAT, FXP_RENAME, FXP_READLINK, FXP_SYMLINK,
    FXP_STATUS = 101, FXP_HANDLE, FXP_DATA, FXP_NAME, FXP_ATTRS,
    FXP_EXTENDED = 200, FXP_EXTENDED_REPLY
};
enum { FX_OK, FX_EOF, FX_NO_SUCH_FILE, FX_PERMISSION_DENIED, FX_FAILURE,
       FX_BAD_MESSAGE, FX_NO_CONNECTION, FX_CONNECTION_LOST, FX_OP_UNSUPPORTED };

#define RSRC_SUFFIX "/..namedfork/rsrc"

#ifdef MAC_PORT
#define EPOCH_OFFSET 2082844800UL       /* 1904 to 1970 */
#else
#define EPOCH_OFFSET 0UL
#endif

typedef struct {
    int    used, isdir, rsrc, eof;
    FILE  *f;
    ShDir  d;
    ShRsrc r;
    long   pos, size;
    char   path[SH_PATH_MAX + 1];
} Handle;

static Handle gH[HANDLES];
static unsigned char out[OUTCAP];
static int on;
static unsigned char gBuf[CHUNK];

/* a WRITE whose data is still arriving */
static struct {
    unsigned long left, id;
    int h, err, discard;
} gW;

static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 |
           (unsigned long)p[2] << 8 | p[3];
}

static void o_begin(int type, unsigned long id)
{
    on = 4;
    out[on++] = (unsigned char)type;
    if (type != FXP_VERSION) {
        out[on++] = (unsigned char)(id >> 24); out[on++] = (unsigned char)(id >> 16);
        out[on++] = (unsigned char)(id >> 8);  out[on++] = (unsigned char)id;
    }
}
static void o_u32(unsigned long v)
{
    if (on + 4 > OUTCAP) return;
    out[on++] = (unsigned char)(v >> 24); out[on++] = (unsigned char)(v >> 16);
    out[on++] = (unsigned char)(v >> 8);  out[on++] = (unsigned char)v;
}
static void o_u64(unsigned long v) { o_u32(0); o_u32(v); }
static void o_str(const void *p, int n)
{
    if (on + 4 + n > OUTCAP) n = 0;
    o_u32(n);
    memcpy(out + on, p, n);
    on += n;
}
static void o_cstr(const char *s) { o_str(s, (int)strlen(s)); }
static void o_send(void)
{
    unsigned long n = on - 4;
    out[0] = (unsigned char)(n >> 24); out[1] = (unsigned char)(n >> 16);
    out[2] = (unsigned char)(n >> 8);  out[3] = (unsigned char)n;
    sshd_send_data(out, on);
}

static void status(unsigned long id, int code, const char *msg)
{
    o_begin(FXP_STATUS, id);
    o_u32(code);
    o_cstr(msg);
    o_cstr("en");
    o_send();
}

typedef struct { const unsigned char *p; int n, bad; } rd;

static unsigned long r_u32(rd *r)
{
    unsigned long v;
    if (r->n < 4) { r->bad = 1; r->n = 0; return 0; }
    v = be32(r->p);
    r->p += 4; r->n -= 4;
    return v;
}
static unsigned long r_u64(rd *r)
{
    unsigned long hi = r_u32(r), lo = r_u32(r);
    if (hi) r->bad = 1;                 /* past 4 GB: no HFS file is */
    return lo;
}
static const unsigned char *r_str(rd *r, int *len)
{
    unsigned long n = r_u32(r);
    const unsigned char *p = r->p;
    if (r->bad || n > (unsigned long)r->n) { r->bad = 1; r->n = 0; *len = 0; return (const unsigned char *)""; }
    r->p += n; r->n -= (int)n;
    *len = (int)n;
    return p;
}

/* A path from the client: UTF-8, relative to the session's folder. */
static int r_path(rd *r, char *path, int *rsrc)
{
    char name[SH_PATH_MAX + 1];
    int n, sl = (int)strlen(RSRC_SUFFIX);
    const unsigned char *p = r_str(r, &n);

    if (r->bad) return -1;
    sshd_name_from_utf8(name, sizeof name, (const char *)p, n);
    n = (int)strlen(name);
    *rsrc = 0;
    if (n > sl && !strcmp(name + n - sl, RSRC_SUFFIX)) {
        name[n - sl] = 0;
        *rsrc = 1;
    }
    sh_resolve(name, path, SH_PATH_MAX + 1);
    return 0;
}

static int r_handle(rd *r)
{
    int n;
    const unsigned char *p = r_str(r, &n);
    if (r->bad || n != 2 || p[0] != 'h' || p[1] >= HANDLES || !gH[p[1]].used) return -1;
    return p[1];
}

static void skip_attrs(rd *r)
{
    unsigned long f = r_u32(r);
    if (f & 1) r_u64(r);
    if (f & 2) { r_u32(r); r_u32(r); }
    if (f & 4) r_u32(r);
    if (f & 8) { r_u32(r); r_u32(r); }
    if (f & 0x80000000UL) {
        unsigned long i, k = r_u32(r);
        int n;
        for (i = 0; i < k && !r->bad; i++) { r_str(r, &n); r_str(r, &n); }
    }
}

static void put_attrs(const ShDirEnt *e, int rsrc)
{
    unsigned long t = e->mtime > EPOCH_OFFSET ? e->mtime - EPOCH_OFFSET : 0;
    o_u32(0x0d);                        /* size, permissions, times */
    o_u64((unsigned long)(rsrc ? e->rsize : e->size));
    o_u32(e->isDir ? 040755 : 0100644);
    o_u32(t);
    o_u32(t);
}

static int do_stat(const char *path, ShDirEnt *e)
{
    if (!strcmp(path, "/")) {           /* the list of volumes */
        memset(e, 0, sizeof *e);
        strcpy(e->name, "/");
        e->isDir = 1;
        return 0;
    }
    return shfs_stat(path, e);
}

static int new_handle(void)
{
    int i;
    for (i = 0; i < HANDLES; i++)
        if (!gH[i].used) {
            memset(&gH[i], 0, sizeof gH[i]);
            gH[i].used = 1;
            return i;
        }
    return -1;
}

static void send_handle(unsigned long id, int h)
{
    unsigned char s[2];
    s[0] = 'h';
    s[1] = (unsigned char)h;
    o_begin(FXP_HANDLE, id);
    o_str(s, 2);
    o_send();
}

static void close_handle(int h)
{
    Handle *x = &gH[h];
    if (x->isdir) shfs_closedir(&x->d);
    else if (x->rsrc) shfs_rsrc_close(&x->r);
    else if (x->f) fclose(x->f);
    x->used = 0;
}

static void do_open(unsigned long id, rd *r)
{
    char path[SH_PATH_MAX + 1];
    int rsrc, h, exists;
    unsigned long fl;
    ShDirEnt e;
    Handle *x;

    if (r_path(r, path, &rsrc)) { status(id, FX_BAD_MESSAGE, "bad request"); return; }
    fl = r_u32(r);
    skip_attrs(r);
    exists = do_stat(path, &e) == 0;
    if (exists && e.isDir) { status(id, FX_FAILURE, "is a folder"); return; }
    if (rsrc && (fl & 2)) { status(id, FX_OP_UNSUPPORTED, "resource forks are read only"); return; }
    if (!exists && !(fl & 8)) { status(id, FX_NO_SUCH_FILE, "no such file"); return; }
    if (exists && (fl & 32) && (fl & 8)) { status(id, FX_FAILURE, "file exists"); return; }
    h = new_handle();
    if (h < 0) { status(id, FX_FAILURE, "too many open files"); return; }
    x = &gH[h];
    strcpy(x->path, path);
    if (rsrc) {
        x->rsrc = 1;
        if (shfs_rsrc_open(path, &x->r)) { x->used = 0; status(id, FX_NO_SUCH_FILE, "no resource fork"); return; }
        x->size = e.rsize;
    } else {
        const char *mode = "rb";
        if (fl & 2) mode = (!exists || (fl & 16)) ? "wb" : "r+b";
        x->f = shfs_fopen(path, mode);
        if (!x->f) { x->used = 0; status(id, FX_PERMISSION_DENIED, "cannot open"); return; }
        fseek(x->f, 0, SEEK_END);
        x->size = ftell(x->f);
        fseek(x->f, 0, SEEK_SET);
        if (fl & 4) x->pos = x->size;
    }
    send_handle(id, h);
}

/* Reads up to n bytes at the handle's position into gBuf. */
static long read_some(Handle *x, long n)
{
    if (x->rsrc) return shfs_rsrc_read(&x->r, (char *)gBuf, n);
    return (long)fread(gBuf, 1, (size_t)n, x->f);
}

static void do_read(unsigned long id, rd *r)
{
    int h = r_handle(r);
    unsigned long off = r_u64(r), len = r_u32(r);
    long n, left;
    Handle *x;

    if (h < 0 || r->bad || gH[h].isdir) { status(id, FX_FAILURE, "bad handle"); return; }
    x = &gH[h];
    if (len > READMAX) len = READMAX;
    if ((long)off >= x->size || !len) { status(id, FX_EOF, "end of file"); return; }
    if (x->rsrc) {
        if ((long)off < x->pos) {       /* only forward: reopen to go back */
            shfs_rsrc_close(&x->r);
            if (shfs_rsrc_open(x->path, &x->r)) { status(id, FX_FAILURE, "cannot reopen"); return; }
            x->pos = 0;
        }
        while (x->pos < (long)off) {
            long want = (long)off - x->pos;
            if (want > CHUNK) want = CHUNK;
            n = read_some(x, want);
            if (n <= 0) { status(id, FX_EOF, "end of file"); return; }
            x->pos += n;
        }
    } else if (x->pos != (long)off && fseek(x->f, (long)off, SEEK_SET)) {
        status(id, FX_EOF, "end of file");
        return;
    }
    x->pos = (long)off;
    n = x->size - (long)off;
    if (n > (long)len) n = (long)len;

    o_begin(FXP_DATA, id);              /* header, then the data as it is read */
    o_u32((unsigned long)n);
    {
        unsigned long total = on - 4 + n;
        out[0] = (unsigned char)(total >> 24); out[1] = (unsigned char)(total >> 16);
        out[2] = (unsigned char)(total >> 8);  out[3] = (unsigned char)total;
        sshd_send_data(out, on);
    }
    for (left = n; left > 0; ) {
        long want = left < CHUNK ? left : CHUNK, got = read_some(x, want);
        if (got <= 0) {                 /* the file shrank: keep the framing */
            memset(gBuf, 0, (size_t)want);
            got = want;
        }
        sshd_send_data(gBuf, (int)got);
        left -= got;
    }
    x->pos += n;
}

static void ls_date(char *out, unsigned long t);

static void do_readdir(unsigned long id, int h)
{
    Handle *x = &gH[h];
    ShDirEnt e;
    int count = 0, countpos;
    char name[SH_NAME_MAX * 3 + 1], longname[300];

    if (x->eof) { status(id, FX_EOF, "end of folder"); return; }
    o_begin(FXP_NAME, id);
    countpos = on;
    o_u32(0);
    while (count < 8 && on < OUTCAP - 800) {
        if (shfs_readdir(&x->d, &e) != 1) { x->eof = 1; break; }
        {
            char date[16];
            long size = e.size + (e.isDir ? 0 : e.rsize);
            ls_date(date, e.mtime > EPOCH_OFFSET ? e.mtime - EPOCH_OFFSET : 0);
            sshd_name_to_utf8(name, sizeof name, e.name);
            snprintf(longname, sizeof longname, "%s    1 mac      mac      %8ld %s %s",
                     e.isDir ? "drwxr-xr-x" : "-rw-r--r--", size, date, name);
        }
        o_cstr(name);
        o_cstr(longname);
        put_attrs(&e, 0);
        count++;
    }
    if (!count) { status(id, FX_EOF, "end of folder"); return; }
    out[countpos] = 0; out[countpos + 1] = 0; out[countpos + 2] = 0;
    out[countpos + 3] = (unsigned char)count;
    o_send();
}

/* "Mon DD HH:MM" for a Unix time, as ls -l shows it. */
static void ls_date(char *out, unsigned long t)
{
    static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    long z = (long)(t / 86400) + 719468, era, doe, yoe, doy, mp, d, m;
    unsigned long s = t % 86400;

    era = z / 146097;                   /* days to civil date (H. Hinnant) */
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    snprintf(out, 16, "%.3s %2d %02d:%02d", mon + 3 * (m - 1), (int)d, (int)(s / 3600 % 24), (int)(s / 60 % 60));
}

static void name_reply(unsigned long id, const char *path, const ShDirEnt *e)
{
    char name[SH_PATH_MAX * 3 + 1];
    sshd_name_to_utf8(name, sizeof name, path);
    o_begin(FXP_NAME, id);
    o_u32(1);
    o_cstr(name);
    o_cstr(name);
    if (e) put_attrs(e, 0);
    else o_u32(0);
    o_send();
}

/* One complete request in p[0..n): type, id, body. */
static void request(const unsigned char *p, int n)
{
    rd r;
    int type = p[0], rsrc, h;
    unsigned long id;
    char path[SH_PATH_MAX + 1], path2[SH_PATH_MAX + 1];
    ShDirEnt e;

    r.p = p + 1; r.n = n - 1; r.bad = 0;
    if (type == FXP_INIT) {
        o_begin(FXP_VERSION, 0);
        o_u32(3);
        o_cstr("limits@openssh.com"); o_cstr("1");
        o_cstr("posix-rename@openssh.com"); o_cstr("1");
        o_send();
        return;
    }
    id = r_u32(&r);
    switch (type) {
    case FXP_OPEN:
        do_open(id, &r);
        return;
    case FXP_CLOSE:
        h = r_handle(&r);
        if (h < 0) { status(id, FX_FAILURE, "bad handle"); return; }
        close_handle(h);
        status(id, FX_OK, "");
        return;
    case FXP_READ:
        do_read(id, &r);
        return;
    case FXP_STAT: case FXP_LSTAT:
        if (r_path(&r, path, &rsrc) || do_stat(path, &e)) { status(id, FX_NO_SUCH_FILE, "no such file"); return; }
        o_begin(FXP_ATTRS, id);
        put_attrs(&e, rsrc);
        o_send();
        return;
    case FXP_FSTAT:
        h = r_handle(&r);
        if (h < 0 || do_stat(gH[h].path, &e)) { status(id, FX_FAILURE, "bad handle"); return; }
        o_begin(FXP_ATTRS, id);
        put_attrs(&e, gH[h].rsrc);
        o_send();
        return;
    case FXP_SETSTAT: case FXP_FSETSTAT:
        status(id, FX_OK, "");          /* HFS has no permissions to set */
        return;
    case FXP_OPENDIR:
        if (r_path(&r, path, &rsrc)) { status(id, FX_BAD_MESSAGE, "bad request"); return; }
        h = new_handle();
        if (h < 0) { status(id, FX_FAILURE, "too many open folders"); return; }
        gH[h].isdir = 1;
        strcpy(gH[h].path, path);
        if (shfs_opendir(path, &gH[h].d)) { gH[h].used = 0; status(id, FX_NO_SUCH_FILE, "no such folder"); return; }
        send_handle(id, h);
        return;
    case FXP_READDIR:
        h = r_handle(&r);
        if (h < 0 || !gH[h].isdir) { status(id, FX_FAILURE, "bad handle"); return; }
        do_readdir(id, h);
        return;
    case FXP_REMOVE:
        if (r_path(&r, path, &rsrc) || shfs_unlink(path)) status(id, FX_FAILURE, "cannot remove");
        else status(id, FX_OK, "");
        return;
    case FXP_MKDIR:
        if (r_path(&r, path, &rsrc) || shfs_mkdir(path)) status(id, FX_FAILURE, "cannot make folder");
        else status(id, FX_OK, "");
        return;
    case FXP_RMDIR:
        if (r_path(&r, path, &rsrc) || shfs_rmdir(path)) status(id, FX_FAILURE, "cannot remove folder");
        else status(id, FX_OK, "");
        return;
    case FXP_REALPATH:
        if (r_path(&r, path, &rsrc)) { status(id, FX_BAD_MESSAGE, "bad request"); return; }
        name_reply(id, path, NULL);
        return;
    case FXP_RENAME:
        if (r_path(&r, path, &rsrc) || r_path(&r, path2, &rsrc) || shfs_rename(path, path2))
            status(id, FX_FAILURE, "cannot rename");
        else
            status(id, FX_OK, "");
        return;
    case FXP_EXTENDED: {
        int ln;
        const unsigned char *x = r_str(&r, &ln);
        if (ln == 18 && !memcmp(x, "limits@openssh.com", 18)) {
            o_begin(FXP_EXTENDED_REPLY, id);
            o_u64(34000);               /* packet */
            o_u64(READMAX);             /* read: streamed from the file */
            o_u64(32768);               /* write: streamed, so any size */
            o_u64(HANDLES);
            o_send();
        } else if (ln == 24 && !memcmp(x, "posix-rename@openssh.com", 24)) {
            if (r_path(&r, path, &rsrc) || r_path(&r, path2, &rsrc)) { status(id, FX_BAD_MESSAGE, "bad request"); return; }
            shfs_unlink(path2);
            if (shfs_rename(path, path2)) status(id, FX_FAILURE, "cannot rename");
            else status(id, FX_OK, "");
        } else {
            status(id, FX_OP_UNSUPPORTED, "not supported");
        }
        return;
    }
    }
    status(id, FX_OP_UNSUPPORTED, "not supported");
}

void sftp_begin(void)
{
    memset(gH, 0, sizeof gH);
    memset(&gW, 0, sizeof gW);
    sshd_app_log("sftp session");
}

void sftp_end(void)
{
    int i;
    for (i = 0; i < HANDLES; i++)
        if (gH[i].used) close_handle(i);
}

/* Data of a WRITE as it arrives. */
static int write_data(const unsigned char *p, int n)
{
    int k = n < (long)gW.left ? n : (int)gW.left;
    if (!gW.discard && !gW.err && k > 0) {
        Handle *x = &gH[gW.h];
        if (fwrite(p, 1, k, x->f) != (size_t)k) gW.err = 1;
        x->pos += k;
        if (x->pos > x->size) x->size = x->pos;
    }
    gW.left -= k;
    if (!gW.left) {
        if (!gW.discard) {
            if (gW.err) status(gW.id, FX_FAILURE, "write failed (disk full?)");
            else status(gW.id, FX_OK, "");
        }
        gW.discard = 0;
    }
    return k;
}

int sftp_input(const unsigned char *p, int n)
{
    int used = 0;

    for (;;) {
        unsigned long len;
        if (gW.left) {
            int k = write_data(p + used, n - used);
            used += k;
            if (gW.left) return used;
            continue;
        }
        if (n - used < 5) return used;
        len = be32(p + used);
        if (len < 1) return -1;
        if (len + 4 <= (unsigned long)(n - used) && p[used + 4] != FXP_WRITE) {
            request(p + used + 4, (int)len);
            used += (int)len + 4;
            continue;
        }
        if (p[used + 4] == FXP_WRITE) {
            /* header: type id handle(4+2) offset(8) datalen(4) = 23 */
            const unsigned char *q = p + used + 4;
            rd r;
            unsigned long id, off, dlen;
            int h;
            if (n - used < 4 + 23) return used;
            r.p = q + 1; r.n = 22; r.bad = 0;
            id = r_u32(&r);
            h = r_handle(&r);
            off = r_u64(&r);
            dlen = r_u32(&r);
            memset(&gW, 0, sizeof gW);
            gW.id = id;
            gW.left = len - 23;          /* what follows, whatever dlen says */
            used += 4 + 23;
            if (r.bad || h < 0 || gH[h].isdir || gH[h].rsrc || dlen != gW.left) {
                status(id, FX_FAILURE, "bad write");
                gW.discard = 1;
            } else {
                Handle *x = &gH[h];
                gW.h = h;
                if (x->pos != (long)off && fseek(x->f, (long)off, SEEK_SET)) gW.err = 1;
                x->pos = (long)off;
            }
            if (!gW.left) write_data(p, 0);
            continue;
        }
        if (len + 4 > 8192) {           /* cannot be held: skip it */
            unsigned long id = n - used >= 9 ? be32(p + used + 5) : 0;
            memset(&gW, 0, sizeof gW);
            gW.left = len - 1;
            gW.discard = 1;
            used += 5;
            status(id, FX_BAD_MESSAGE, "request too long");
            continue;
        }
        return used;
    }
}
