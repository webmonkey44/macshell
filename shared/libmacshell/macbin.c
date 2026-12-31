/*
 * macbin.c -- "unbin" and "macbin": MacBinary to a Mac file and back.
 *
 * A Mac file has two forks and Finder info (type, creator, flags).
 * Programs like sftp, scp and most of the Internet move one stream of
 * bytes, so a Mac file travels as MacBinary: a 128-byte header, the
 * data fork and the resource fork, each padded to 128 bytes.
 *
 *   unbin [-f] FILE.bin [OUT]   make the Mac file the header names
 *   macbin FILE [OUT.bin]       pack a Mac file into one stream
 *
 * Reads MacBinary I, II and III; writes II (with III's signature).
 * Streams through one small buffer, so file size does not matter.
 */
#include <stdio.h>
#include <string.h>
#include "shell.h"
#include "commands.h"
#include "shellfs.h"

static unsigned char gBuf[2048];

static unsigned crc16(const unsigned char *p, int n)
{
    unsigned crc = 0;
    int i;
    while (n--) {
        crc ^= (unsigned)*p++ << 8;
        for (i = 0; i < 8; i++)
            crc = crc & 0x8000 ? (crc << 1 ^ 0x1021) & 0xFFFF : crc << 1 & 0xFFFF;
    }
    return crc;
}

static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 |
           (unsigned long)p[2] << 8 | p[3];
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}

/* Copies n bytes from f to the data file d or, when d is NULL, to the
 * resource fork r. Returns 0 when all of it arrived. */
static int copy_out(FILE *f, unsigned long n, FILE *d, ShRsrc *r)
{
    while (n) {
        size_t k = n < sizeof gBuf ? (size_t)n : sizeof gBuf;
        if (fread(gBuf, 1, k, f) != k) return -1;
        if (d ? fwrite(gBuf, 1, k, d) != k
              : shfs_rsrc_write(r, (char *)gBuf, (long)k) != (long)k)
            return -1;
        n -= k;
    }
    return 0;
}

static int skip(FILE *f, unsigned long n)
{
    while (n) {
        size_t k = n < sizeof gBuf ? (size_t)n : sizeof gBuf;
        if (fread(gBuf, 1, k, f) != k) return -1;
        n -= k;
    }
    return 0;
}

static unsigned long pad128(unsigned long n) { return (128 - n % 128) % 128; }

int do_unbin(int argc, char **argv)
{
    char in[SH_PATH_MAX + 1], outp[SH_PATH_MAX + 1], name[64];
    unsigned char h[128], fi[16];
    unsigned long dlen, rlen, slen;
    int force = 0, a = 1, n, i, rc = 1;
    FILE *f, *d;
    ShDirEnt e;
    ShRsrc r;

    if (a < argc && !strcmp(argv[a], "-f")) { force = 1; a++; }
    if (a >= argc || argc - a > 2) {
        sh_out("usage: unbin [-f] FILE.bin [OUT]");
        return 2;
    }
    sh_resolve(argv[a], in, sizeof in);
    f = shfs_fopen(in, "rb");
    if (!f) { sh_outf("unbin: %s: cannot open\n", argv[a]); return 1; }
    n = (int)fread(h, 1, 128, f);
    dlen = be32(h + 83);
    rlen = be32(h + 87);
    if (n != 128 || h[0] || h[74] || h[82] || h[1] < 1 || h[1] > 63 ||
        dlen > 0x7FFFFFFFUL || rlen > 0x7FFFFFFFUL ||
        ((h[122] >= 129 || be32(h + 102) == 0x6D42494EUL) &&   /* "mBIN" */
         (unsigned)(h[124] << 8 | h[125]) != crc16(h, 124))) {
        sh_outf("unbin: %s: not MacBinary\n", argv[a]);
        fclose(f);
        return 1;
    }
    memcpy(name, h + 2, h[1]);
    name[h[1]] = 0;
    for (i = 0; name[i]; i++)               /* a '/' in an HFS name */
        if (name[i] == '/') name[i] = ':';

    if (argc - a == 2) {
        sh_resolve(argv[a + 1], outp, sizeof outp);
        /* OUT may be a folder: the file goes in it, under its own name */
        if (shfs_stat(outp, &e) == 0 && e.isDir) {
            n = (int)strlen(outp);
            if (n + 1 + (int)strlen(name) >= (int)sizeof outp) {
                sh_outf("unbin: %s: name too long\n", outp);
                fclose(f); return 1;
            }
            snprintf(outp + n, sizeof outp - n, "%s%s",
                     n > 0 && outp[n - 1] == '/' ? "" : "/", name);
        }
    } else {                                /* beside the .bin file */
        char *sl;
        snprintf(outp, sizeof outp, "%s", in);
        sl = strrchr(outp, '/');
        if (sl) sl[1] = 0; else outp[0] = 0;
        n = (int)strlen(outp);
        snprintf(outp + n, sizeof outp - n, "%s", name);
    }
    if (!strcmp(outp, in)) {
        sh_out("unbin: the output would replace the input; name another");
        fclose(f);
        return 1;
    }
    if (!force && shfs_stat(outp, &e) == 0) {
        sh_outf("unbin: %s exists; -f replaces it\n", outp);
        fclose(f);
        return 1;
    }

    slen = h[120] << 8 | h[121];            /* MacBinary II secondary header */
    if (skip(f, slen + pad128(slen))) goto short_file;

    d = shfs_fopen(outp, "wb");
    if (!d) { sh_outf("unbin: %s: cannot create\n", outp); fclose(f); return 1; }
    if (copy_out(f, dlen, d, NULL)) { fclose(d); goto short_file; }
    if (fclose(d)) { sh_outf("unbin: %s: write failed (disk full?)\n", outp); goto done; }
    if (skip(f, pad128(dlen))) goto short_file;

    if (rlen) {
        if (shfs_rsrc_create(outp, &r)) {
            sh_outf("unbin: %s: no resource fork here; kept the data fork only\n", outp);
        } else {
            int bad = copy_out(f, rlen, NULL, &r);
            shfs_rsrc_close(&r);
            if (bad) goto short_file;
        }
    }

    memcpy(fi, h + 65, 8);                  /* type, creator */
    fi[8] = h[73];                          /* flags, high byte */
    fi[9] = h[122] >= 129 ? h[101] : 0;     /* low byte: MacBinary II on */
    fi[8] &= (unsigned char)~0x01;          /* kHasBeenInited (0x0100): the Finder places it */
    fi[9] &= (unsigned char)~0x01;          /* kIsOnDesk */
    memset(fi + 10, 0, 6);                  /* no old window position */
    shfs_finfo(outp, fi, 1);
    sh_outf("%s: %lu data + %lu resource bytes, type %.4s creator %.4s\n",
            outp, dlen, rlen, (char *)h + 65, (char *)h + 69);
    rc = 0;
    goto done;

short_file:
    sh_outf("unbin: %s: cut short or unreadable\n", argv[a]);
done:
    fclose(f);
    return rc;
}

int do_macbin(int argc, char **argv)
{
    char in[SH_PATH_MAX + 1], outp[SH_PATH_MAX + 1];
    const char *leaf;
    unsigned char h[128], fi[16];
    unsigned long dlen, rlen, t;
    int n, rc = 1;
    FILE *f, *o;
    ShDirEnt e;
    ShRsrc r;

    if (argc < 2 || argc > 3) { sh_out("usage: macbin FILE [OUT.bin]"); return 2; }
    sh_resolve(argv[1], in, sizeof in);
    if (shfs_stat(in, &e) || e.isDir) { sh_outf("macbin: %s: no such file\n", argv[1]); return 1; }
    if (argc == 3) sh_resolve(argv[2], outp, sizeof outp);
    else snprintf(outp, sizeof outp, "%.240s.bin", in);
    leaf = strrchr(in, '/');
    leaf = leaf ? leaf + 1 : in;

    memset(h, 0, sizeof h);
    n = (int)strlen(leaf);
    if (n > 63) n = 63;
    h[1] = (unsigned char)n;
    memcpy(h + 2, leaf, n);
    for (n = 0; n < h[1]; n++)
        if (h[2 + n] == ':') h[2 + n] = '/';
    if (shfs_finfo(in, fi, 0) == 0) {
        memcpy(h + 65, fi, 8);
        h[73] = fi[8];
        h[101] = fi[9];
        memcpy(h + 75, fi + 10, 6);
    } else {
        memcpy(h + 65, "BINA????", 8);
    }
    dlen = (unsigned long)e.size;
    rlen = (unsigned long)e.rsize;
    put32(h + 83, dlen);
    put32(h + 87, rlen);
    t = e.mtime;
#ifndef MAC_PORT
    t += 2082844800UL;                      /* Unix time to Mac time */
#endif
    put32(h + 91, t);
    put32(h + 95, t);
    put32(h + 102, 0x6D42494EUL);           /* "mBIN", MacBinary III */
    h[122] = 130;
    h[123] = 129;
    n = (int)crc16(h, 124);
    h[124] = (unsigned char)(n >> 8);
    h[125] = (unsigned char)n;

    o = shfs_fopen(outp, "wb");
    if (!o) { sh_outf("macbin: %s: cannot create\n", outp); return 1; }
    fwrite(h, 1, 128, o);
    f = shfs_fopen(in, "rb");
    if (!f) { sh_outf("macbin: %s: cannot open\n", argv[1]); goto done; }
    if (copy_out(f, dlen, o, NULL)) { fclose(f); goto bad; }
    fclose(f);
    memset(gBuf, 0, 128);
    fwrite(gBuf, 1, pad128(dlen), o);
    if (rlen) {
        unsigned long left = rlen;
        if (shfs_rsrc_open(in, &r)) goto bad;
        while (left) {
            long k = shfs_rsrc_read(&r, (char *)gBuf, left < sizeof gBuf ? (long)left : (long)sizeof gBuf);
            if (k <= 0) break;
            fwrite(gBuf, 1, (size_t)k, o);
            left -= (unsigned long)k;
        }
        shfs_rsrc_close(&r);
        if (left) goto bad;
        memset(gBuf, 0, 128);
        fwrite(gBuf, 1, pad128(rlen), o);
    }
    if (fclose(o)) { o = NULL; goto bad; }
    sh_outf("%s: %lu data + %lu resource bytes\n", outp, dlen, rlen);
    return 0;
bad:
    sh_outf("macbin: %s: read or write failed\n", argv[1]);
done:
    if (o) fclose(o);
    return rc;
}
