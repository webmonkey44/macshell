/*
 * macarc.c -- BinHex 4 in and out, and StuffIt archives out.
 *
 *   binhex FILE [OUT.hqx]           a Mac file as 7-bit text
 *   unbinhex [-f] FILE.hqx [OUT]    and back
 *   unsit [-f] [-l] FILE.sit [DIR]  unpack a StuffIt archive
 *
 * unsit reads classic StuffIt archives (StuffIt 1.5 to 4.5, "SIT!"),
 * also inside a MacBinary file or a self-extracting application, with
 * the methods StuffIt used for them: none, RLE, LZW, Huffman and
 * LZ+Huffman (method 13). It does not read StuffIt 5 archives,
 * Arsenic (method 15) or encrypted entries, and says so.
 *
 * Everything streams. The largest buffer, the 64 KB window of method
 * 13 or the LZW tables, is allocated for one fork and freed after.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shell.h"
#include "commands.h"
#include "shellfs.h"
#include "sit13tab.h"

#ifdef MAC_PORT
#define NL "\r"
#else
#define NL "\n"
#endif

/* ---- CRCs ---- */

static unsigned short gCcitt[256], gIbm[256];

static void crc_init(void)
{
    int i, k;
    if (gCcitt[1]) return;
    for (i = 0; i < 256; i++) {
        unsigned c = (unsigned)i << 8, r = (unsigned)i;
        for (k = 0; k < 8; k++) {
            c = c & 0x8000 ? (c << 1 ^ 0x1021) : c << 1;
            r = r & 1 ? (r >> 1 ^ 0xA001) : r >> 1;
        }
        gCcitt[i] = (unsigned short)c;
        gIbm[i] = (unsigned short)r;
    }
}

/* BinHex: CRC-CCITT, high bit first. */
static unsigned ccitt(unsigned crc, int b)
{
    return (crc << 8 ^ gCcitt[(crc >> 8 ^ (unsigned)b) & 0xFF]) & 0xFFFF;
}

/* StuffIt: CRC-16 as in ARC, low bit first. */
static unsigned ibm(unsigned crc, int b)
{
    return crc >> 8 ^ gIbm[(crc ^ (unsigned)b) & 0xFF];
}

static unsigned long be32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 |
           (unsigned long)p[2] << 8 | p[3];
}

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }

/* ---- output: one fork, data or resource, with a CRC ---- */

typedef struct {
    FILE *f;                /* data fork, or NULL for the resource fork */
    ShRsrc r;
    unsigned long left;     /* bytes still expected */
    unsigned crc;
    int ibm, err, n;
    unsigned char buf[512];
} Out;

static void out_flush(Out *o)
{
    if (o->n && !o->err) {
        if (o->f ? fwrite(o->buf, 1, (size_t)o->n, o->f) != (size_t)o->n
                 : shfs_rsrc_write(&o->r, (char *)o->buf, o->n) != o->n)
            o->err = 1;
    }
    o->n = 0;
}

static void put(Out *o, int b)
{
    if (!o->left) return;
    o->left--;
    o->crc = o->ibm ? ibm(o->crc, b) : ccitt(o->crc, b);
    o->buf[o->n++] = (unsigned char)b;
    if (o->n == (int)sizeof o->buf) out_flush(o);
}

/* Opens fork `rsrc` of path for writing. The data fork must exist first. */
static int out_open(Out *o, const char *path, int rsrc, unsigned long len, int ibmcrc)
{
    memset(o, 0, sizeof *o);
    o->left = len;
    o->ibm = ibmcrc;
    if (!rsrc) {
        o->f = shfs_fopen(path, "wb");
        return o->f ? 0 : -1;
    }
    if (!len) {                     /* empty any old one (-f) */
        if (shfs_rsrc_create(path, &o->r) == 0) shfs_rsrc_close(&o->r);
        return 0;
    }
    return shfs_rsrc_create(path, &o->r);
}

static int out_close(Out *o)
{
    out_flush(o);
    if (o->f) { if (fclose(o->f)) o->err = 1; }
    else if (o->r.open) shfs_rsrc_close(&o->r);
    return o->err;
}

/* Names in archives may hold '/', and on Unix "." or "..": keep them
 * one plain path component. */
static void safe_name(char *d, const unsigned char *s, int n)
{
    int i;
    if (n <= 0) { strcpy(d, "untitled"); return; }
    for (i = 0; i < n; i++)
        d[i] = s[i] == '/' ? ':' : s[i] ? (char)s[i] : '_';
    d[n] = 0;
    if (!strcmp(d, ".") || !strcmp(d, "..")) d[0] = '_';
}

/* dir/name; -1 when it does not fit. */
static int join(char *out, int cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", strcmp(dir, "/") ? dir : "", name);
    return n < 0 || n >= cap ? -1 : 0;
}

static void dirname_of(char *out, int cap, const char *path)
{
    char *sl;
    snprintf(out, cap, "%s", path);
    sl = strrchr(out, '/');
    if (sl && sl != out) *sl = 0;
    else if (sl) sl[1] = 0;
    else snprintf(out, cap, "%s", sh_cwd());
}

static void set_info(const char *path, const unsigned char *type8, unsigned flags)
{
    unsigned char fi[16];
    memcpy(fi, type8, 8);
    fi[8] = (unsigned char)((flags >> 8) & 0xFE); /* kHasBeenInited off: */
    fi[9] = (unsigned char)(flags & 0xFE);        /* the Finder places it */
    memset(fi + 10, 0, 6);
    shfs_finfo(path, fi, 1);
}

/* ================= BinHex 4.0 ================= */

static const char kHqx[] =
    "!\"#$%&'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ[`abcdefhijklmpqr";

typedef struct {
    FILE *f;
    unsigned long bits;
    int nbits, end, rep, last;
} Hq;

static int hq_raw(Hq *h)
{
    while (h->nbits < 8) {
        int c;
        const char *p;
        if (h->end) return -1;
        c = getc(h->f);
        if (c == EOF || c == ':') { h->end = 1; return -1; }
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        p = strchr(kHqx, c);
        if (!p || !c) { h->end = 2; return -1; }
        h->bits = (h->bits << 6 | (unsigned long)(p - kHqx)) & 0xFFFFFF;
        h->nbits += 6;
    }
    h->nbits -= 8;
    return (int)(h->bits >> h->nbits & 0xFF);
}

/* The next byte after the 0x90 run-length step. */
static int hq_byte(Hq *h)
{
    for (;;) {
        int b, n;
        if (h->rep) { h->rep--; return h->last; }
        b = hq_raw(h);
        if (b != 0x90) { if (b >= 0) h->last = b; return b; }
        n = hq_raw(h);
        if (n < 0) return -1;
        if (n == 0) { h->last = 0x90; return 0x90; }
        h->rep = n - 1;                 /* the byte before, n times in all */
    }
}

/* Skips to the ':' after the "(This file must be converted with
 * BinHex" line, or after a line that is only ':'-led text. */
static int hq_start(FILE *f)
{
    char line[96];
    int c, n = 0, tag = 0;
    while ((c = getc(f)) != EOF) {
        if (c == '\r' || c == '\n') {
            line[n] = 0;
            if (strstr(line, "(This file must be converted with BinHex")) tag = 1;
            n = 0;
            continue;
        }
        if (n == 0 && c == ':' && tag) return 0;
        if (n < (int)sizeof line - 1) line[n++] = (char)c;
    }
    return -1;
}

int do_unbinhex(int argc, char **argv)
{
    char in[SH_PATH_MAX + 1], outp[SH_PATH_MAX + 1], name[64];
    unsigned char h[32];
    unsigned long len[2];
    unsigned crc, want;
    int force = 0, a = 1, i, b, n, fork, rc = 1;
    FILE *f;
    ShDirEnt e;
    Hq hq;
    Out o;

    crc_init();
    if (a < argc && !strcmp(argv[a], "-f")) { force = 1; a++; }
    if (a >= argc || argc - a > 2) { sh_out("usage: unbinhex [-f] FILE.hqx [OUT]"); return 2; }
    sh_resolve(argv[a], in, sizeof in);
    f = shfs_fopen(in, "rb");
    if (!f) { sh_outf("unbinhex: %s: cannot open\n", argv[a]); return 1; }
    if (hq_start(f)) { sh_outf("unbinhex: %s: not BinHex 4.0\n", argv[a]); fclose(f); return 1; }
    memset(&hq, 0, sizeof hq);
    hq.f = f;

    crc = 0;
    n = hq_byte(&hq);
    if (n < 1 || n > 63) goto bad;
    crc = ccitt(crc, n);
    for (i = 0; i < n; i++) {
        if ((b = hq_byte(&hq)) < 0) goto bad;
        name[i] = (char)b;
        crc = ccitt(crc, b);
    }
    for (i = 0; i < 19; i++) {          /* version, type, creator, flags, 2 lengths */
        if ((b = hq_byte(&hq)) < 0) goto bad;
        h[i] = (unsigned char)b;
        crc = ccitt(crc, b);
    }
    want = (unsigned)hq_byte(&hq) << 8;
    want |= (unsigned)hq_byte(&hq);
    if (crc != want) { sh_outf("unbinhex: %s: header checksum wrong\n", argv[a]); goto done; }
    len[0] = be32(h + 11);
    len[1] = be32(h + 15);

    if (argc - a == 2) sh_resolve(argv[a + 1], outp, sizeof outp);
    else {
        char dir[SH_PATH_MAX + 1], leaf[64];
        safe_name(leaf, (unsigned char *)name, n);
        dirname_of(dir, sizeof dir, in);
        if (join(outp, sizeof outp, dir, leaf)) { sh_out("unbinhex: path too long"); goto done; }
    }
    if (!force && shfs_stat(outp, &e) == 0) {
        sh_outf("unbinhex: %s exists; -f replaces it\n", outp);
        goto done;
    }
    for (fork = 0; fork < 2; fork++) {
        unsigned long k;
        if (out_open(&o, outp, fork, len[fork], 0)) {
            if (fork) {                 /* no forks on this host: skip it */
                sh_outf("unbinhex: %s: no resource fork here; kept the data fork only\n", outp);
                for (k = 0; k < len[1]; k++) hq_byte(&hq);
                hq_byte(&hq); hq_byte(&hq);
                continue;
            }
            sh_outf("unbinhex: %s: cannot create\n", outp);
            goto done;
        }
        for (k = 0; k < len[fork]; k++) {
            if ((b = hq_byte(&hq)) < 0) { out_close(&o); goto bad; }
            put(&o, b);
        }
        crc = o.crc;
        want = (unsigned)hq_byte(&hq) << 8;
        want |= (unsigned)hq_byte(&hq);
        if (out_close(&o)) { sh_outf("unbinhex: %s: write failed (disk full?)\n", outp); goto done; }
        if (crc != want) {
            sh_outf("unbinhex: %s: %s fork checksum wrong\n", outp, fork ? "resource" : "data");
            goto done;
        }
    }
    set_info(outp, h + 1, be16(h + 9));
    sh_outf("%s: %lu data + %lu resource bytes, type %.4s creator %.4s\n",
            outp, len[0], len[1], (char *)h + 1, (char *)h + 5);
    rc = 0;
    goto done;
bad:
    sh_outf("unbinhex: %s: cut short or damaged\n", argv[a]);
done:
    fclose(f);
    return rc;
}

/* ---- encoding ---- */

typedef struct {
    FILE *f;
    unsigned long bits;
    int nbits, col, run, last, err;
    unsigned crc;
} Hw;

static void hw_char(Hw *w, int v)
{
    if (w->col == 64) { fputs(NL, w->f); w->col = 0; }
    putc(kHqx[v & 63], w->f);
    w->col++;
}

static void hw_raw(Hw *w, int b)
{
    w->bits = (w->bits << 8 | (unsigned)b) & 0xFFFFFF;
    w->nbits += 8;
    while (w->nbits >= 6) {
        w->nbits -= 6;
        hw_char(w, (int)(w->bits >> w->nbits));
    }
}

static void hw_run(Hw *w)
{
    if (w->run > 1) {
        if (w->run == 2) {
            if (w->last == 0x90) { hw_raw(w, 0x90); hw_raw(w, 0); }
            else hw_raw(w, w->last);
        } else {
            hw_raw(w, 0x90);
            hw_raw(w, w->run);
        }
    }
    w->run = 0;
}

/* One byte through the CRC and the run-length step. A run of the same
 * byte becomes "byte 0x90 count"; 0x90 itself becomes "0x90 0". */
static void hw_byte(Hw *w, int b)
{
    w->crc = ccitt(w->crc, b);
    if (w->run && b == w->last && w->last != 0x90 && w->run < 255) { w->run++; return; }
    hw_run(w);
    if (b == 0x90) { hw_raw(w, 0x90); hw_raw(w, 0); }
    else hw_raw(w, b);
    w->last = b;
    w->run = 1;
}

static void hw_crc(Hw *w)
{
    unsigned c = w->crc;
    hw_byte(w, (int)(c >> 8));
    hw_byte(w, (int)(c & 0xFF));
    w->crc = 0;
}

int do_binhex(int argc, char **argv)
{
    char in[SH_PATH_MAX + 1], outp[SH_PATH_MAX + 1];
    const char *leaf;
    unsigned char fi[16], buf[256];
    long n;
    int i, len, rc = 1;
    FILE *f, *o;
    ShDirEnt e;
    ShRsrc r;
    Hw w;

    crc_init();
    if (argc < 2 || argc > 3) { sh_out("usage: binhex FILE [OUT.hqx]"); return 2; }
    sh_resolve(argv[1], in, sizeof in);
    if (shfs_stat(in, &e) || e.isDir) { sh_outf("binhex: %s: no such file\n", argv[1]); return 1; }
    if (argc == 3) sh_resolve(argv[2], outp, sizeof outp);
    else snprintf(outp, sizeof outp, "%.240s.hqx", in);
    leaf = strrchr(in, '/');
    leaf = leaf ? leaf + 1 : in;
    if (shfs_finfo(in, fi, 0)) { memcpy(fi, "BINA????", 8); fi[8] = fi[9] = 0; }

    o = shfs_fopen(outp, "wb");
    if (!o) { sh_outf("binhex: %s: cannot create\n", outp); return 1; }
    fputs("(This file must be converted with BinHex 4.0)" NL ":", o);
    memset(&w, 0, sizeof w);
    w.f = o;
    w.col = 1;
    len = (int)strlen(leaf);
    if (len > 63) len = 63;
    hw_byte(&w, len);
    for (i = 0; i < len; i++) hw_byte(&w, leaf[i] == ':' ? '/' : leaf[i]);
    hw_byte(&w, 0);
    for (i = 0; i < 10; i++) hw_byte(&w, fi[i]);
    for (i = 24; i >= 0; i -= 8) hw_byte(&w, (int)((unsigned long)e.size >> i & 0xFF));
    for (i = 24; i >= 0; i -= 8) hw_byte(&w, (int)((unsigned long)e.rsize >> i & 0xFF));
    hw_crc(&w);

    f = shfs_fopen(in, "rb");
    if (!f) goto bad;
    while ((n = (long)fread(buf, 1, sizeof buf, f)) > 0)
        for (i = 0; i < n; i++) hw_byte(&w, buf[i]);
    fclose(f);
    hw_crc(&w);
    if (e.rsize > 0) {
        if (shfs_rsrc_open(in, &r)) goto bad;
        while ((n = shfs_rsrc_read(&r, (char *)buf, sizeof buf)) > 0)
            for (i = 0; i < n; i++) hw_byte(&w, buf[i]);
        shfs_rsrc_close(&r);
    }
    hw_crc(&w);
    hw_run(&w);
    if (w.nbits) hw_char(&w, (int)(w.bits << (6 - w.nbits)));
    fputs(":" NL, o);
    if (fclose(o)) { o = NULL; goto bad; }
    sh_outf("%s: %ld data + %ld resource bytes\n", outp, e.size, e.rsize);
    return 0;
bad:
    if (o) fclose(o);
    sh_outf("binhex: %s: read or write failed\n", argv[1]);
    return rc;
}

/* ================= StuffIt ================= */

/* Compressed input: at most `left` bytes, then zeros. */
typedef struct {
    FILE *f;
    unsigned long left, bits;
    int nbits, dry;         /* bytes asked for past the end */
} In;

static int in_byte(In *s)
{
    int c;
    if (!s->left) { if (s->dry < 1000) s->dry++; return 0; }
    s->left--;
    c = getc(s->f);
    return c == EOF ? 0 : c;
}

static unsigned in_le(In *s, int n)       /* n <= 16, low bit first */
{
    unsigned v;
    while (s->nbits < n) {
        s->bits |= (unsigned long)in_byte(s) << s->nbits;
        s->nbits += 8;
    }
    v = (unsigned)(s->bits & ((1UL << n) - 1));
    s->bits >>= n;
    s->nbits -= n;
    return v;
}

static int in_be1(In *s)                  /* one bit, high bit first */
{
    if (!s->nbits) { s->bits = (unsigned long)in_byte(s); s->nbits = 8; }
    s->nbits--;
    return (int)(s->bits >> s->nbits & 1);
}

/* Method 1: 0x90 run lengths, as in BinHex. */
static void sit_rle(In *s, Out *o)
{
    int last = 0;
    while (o->left && s->left) {
        int b = in_byte(s), n;
        if (b != 0x90) { put(o, b); last = b; continue; }
        n = in_byte(s);
        if (n == 0) { put(o, 0x90); last = 0x90; }
        else while (--n > 0) put(o, last);
    }
}

/* Method 2: LZW as in Unix compress, 14 bits, block mode. Codes come
 * in groups of eight; when the code width changes or the table is
 * cleared, the rest of the group is skipped, as compress did. */
static int sit_lzw(In *s, Out *o)
{
    unsigned short *prefix = malloc(16384 * sizeof *prefix);
    unsigned char *suffix = malloc(16384), *stack = malloc(16384);
    unsigned char g[16];
    int nbits = 9, maxcode = 511, freeent = 257, clear = 0;
    int off = 0, size = 0, oldcode, code, incode, fin, sp, i, rc = 0;

    if (!prefix || !suffix || !stack) { free(prefix); free(suffix); free(stack); return -2; }
    for (i = 0; i < 256; i++) { prefix[i] = 0; suffix[i] = (unsigned char)i; }

#define GETCODE(c) do { \
        if (clear || off >= size || freeent > maxcode) { \
            if (freeent > maxcode) { nbits++; maxcode = nbits == 14 ? 16384 : (1 << nbits) - 1; } \
            if (clear) { nbits = 9; maxcode = 511; clear = 0; } \
            for (size = 0; size < nbits && s->left; size++) g[size] = (unsigned char)in_byte(s); \
            if (!size) { c = -1; break; } \
            off = 0; size = size * 8 - (nbits - 1); \
        } \
        { int bo = off >> 3, sh = off & 7; \
          unsigned long v = (unsigned long)g[bo] | (unsigned long)g[bo + 1] << 8 | \
                            (unsigned long)g[bo + 2] << 16; \
          c = (int)(v >> sh & ((1UL << nbits) - 1)); } \
        off += nbits; \
    } while (0)

    memset(g, 0, sizeof g);
    GETCODE(oldcode);
    if (oldcode < 0) goto end;
    if (oldcode > 255) { rc = -1; goto end; }
    fin = oldcode;
    put(o, fin);
    while (o->left) {
        GETCODE(code);
        if (code < 0) break;
        if (code == 256) {
            for (i = 0; i < 256; i++) prefix[i] = 0;
            clear = 1;
            freeent = 256;
            GETCODE(code);
            if (code < 0) break;
        }
        if (code > freeent) { rc = -1; break; }     /* damaged */
        incode = code;
        sp = 0;
        if (code >= freeent) { stack[sp++] = (unsigned char)fin; code = oldcode; }
        while (code >= 256 && sp < 16383) { stack[sp++] = suffix[code]; code = prefix[code]; }
        stack[sp++] = (unsigned char)(fin = suffix[code]);
        while (sp) put(o, stack[--sp]);
        if (freeent < 16384) {
            prefix[freeent] = (unsigned short)oldcode;
            suffix[freeent] = (unsigned char)fin;
            freeent++;
        }
        oldcode = incode;
    }
#undef GETCODE
end:
    free(prefix); free(suffix); free(stack);
    return rc;
}

/* Method 3: a Huffman tree sent first, high bit first: 1 then a
 * byte is a leaf, 0 is a branch, zero side first. */
static int sit_huff(In *s, Out *o)
{
    /* node[i][bit]: >= 0 another node, < 0 the leaf -1 - byte. Slot
     * k means node[k >> 1][k & 1]; node 511 holds the root. */
    short (*node)[2] = malloc(512 * sizeof *node);
    short *pend = malloc(512 * sizeof *pend);
    int n = 0, np = 0, cur, k;

    if (!node || !pend) { free(node); free(pend); return -2; }
    pend[np++] = 511 * 2;
    while (np) {
        int slot = pend[--np];
        short idx;
        if (in_be1(s)) {
            int val = 0;
            for (k = 0; k < 8; k++) val = val << 1 | in_be1(s);
            idx = (short)(-1 - val);
        } else {
            if (n >= 511 || np > 508) { free(node); free(pend); return -1; }
            idx = (short)n++;
            pend[np++] = idx * 2 + 1;     /* the one side after */
            pend[np++] = idx * 2;         /* the zero side */
        }
        node[slot >> 1][slot & 1] = idx;
    }
    while (o->left && s->dry < 8) {     /* a damaged size cannot fill the disk */
        cur = node[511][0];
        while (cur >= 0) cur = node[cur][in_be1(s)];
        put(o, -1 - cur);
    }
    free(node);
    free(pend);
    return 0;
}

/* ---- method 13 ---- */

typedef struct {
    unsigned short count[33];
    unsigned short sym[321];
} Code;

static int build(Code *c, const unsigned char *len, int n)
{
    unsigned short offs[33];
    int i, l;
    memset(c->count, 0, sizeof c->count);
    for (i = 0; i < n; i++) if (len[i] <= 32) c->count[len[i]]++;
    c->count[0] = 0;
    offs[1] = 0;
    for (l = 1; l < 32; l++) offs[l + 1] = (unsigned short)(offs[l] + c->count[l]);
    for (i = 0; i < n; i++)
        if (len[i] >= 1 && len[i] <= 32) c->sym[offs[len[i]]++] = (unsigned short)i;
    return 0;
}

/* Canonical code, shortest codes all zeros, code bits high first,
 * stream bits low first. */
static int decode(In *s, const Code *c)
{
    unsigned long code = 0, first = 0;      /* unsigned: wraps, never overflows */
    int index = 0, l;
    for (l = 1; l <= 32; l++) {
        unsigned cnt;
        code |= in_le(s, 1);
        cnt = c->count[l];
        if (code - first < cnt) return c->sym[index + (int)(code - first)];
        index += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    return -1;
}

static int meta(In *s)
{
    unsigned v = 0;
    int n, i;
    for (n = 1; n <= 12; n++) {
        v |= in_le(s, 1) << (n - 1);
        for (i = 0; i < 37; i++)
            if (kMetaLen[i] == n && kMetaCode[i] == v) return i;
    }
    return -1;
}

static int read_lengths(In *s, unsigned char *out, int n)
{
    int i, len = 0, k;
    for (i = 0; i < n; i++) {
        int v = meta(s);
        switch (v) {
        case -1: return -1;
        case 31: len = -1; break;
        case 32: len++; break;
        case 33: len--; break;
        case 34: if (in_le(s, 1)) { if (i >= n) return -1; out[i++] = (unsigned char)(len > 0 ? len : 0); } break;
        case 35: k = (int)in_le(s, 3) + 2; goto rep;
        case 36: k = (int)in_le(s, 6) + 10;
        rep:
            while (k--) { if (i >= n) return -1; out[i++] = (unsigned char)(len > 0 ? len : 0); }
            break;
        default: len = v + 1; break;
        }
        if (i >= n) return -1;
        out[i] = (unsigned char)(len > 0 ? len : 0);
    }
    return 0;
}

static int sit_13(In *s, Out *o)
{
    unsigned char *win = calloc(65536UL, 1);
    Code *c = malloc(3 * sizeof *c);
    unsigned char *len = malloc(321);
    const Code *first, *second, *cur;
    unsigned pos = 0;
    int v, rc = 0;

    if (!win || !c || !len) { rc = -2; goto end; }
    v = in_byte(s);
    if (v >> 4 == 0) {
        if (read_lengths(s, len, 321)) { rc = -1; goto end; }
        build(&c[0], len, 321);
        if (v & 8) c[1] = c[0];
        else {
            if (read_lengths(s, len, 321)) { rc = -1; goto end; }
            build(&c[1], len, 321);
        }
        if (read_lengths(s, len, (v & 7) + 10)) { rc = -1; goto end; }
        build(&c[2], len, (v & 7) + 10);
    } else if (v >> 4 <= 5) {
        int t = (v >> 4) - 1;
        build(&c[0], kFirst[t], 321);
        build(&c[1], kSecond[t], 321);
        build(&c[2], kOffset[t], kOffsetSize[t]);
    } else { rc = -1; goto end; }

    first = &c[0];
    second = &c[1];
    cur = first;
    while (o->left && s->dry < 8) {
        int n, bl;
        unsigned off;
        v = decode(s, cur);
        if (v < 0) { rc = -1; break; }
        if (v < 256) {
            put(o, v);
            win[pos++ & 0xFFFF] = (unsigned char)v;
            cur = first;
            continue;
        }
        cur = second;
        if (v < 0x13E) n = v - 0x100 + 3;
        else if (v == 0x13E) n = (int)in_le(s, 10) + 65;
        else if (v == 0x13F) n = (int)in_le(s, 15) + 65;
        else break;                         /* the end symbol */
        bl = decode(s, &c[2]);
        if (bl < 0) { rc = -1; break; }
        off = bl == 0 ? 1 : bl == 1 ? 2 : (1U << (bl - 1)) + in_le(s, bl - 1) + 1;
        while (n-- > 0) {
            unsigned char b = win[(pos - off) & 0xFFFF];
            win[pos++ & 0xFFFF] = b;
            put(o, b);
        }
    }
end:
    free(win); free(c); free(len);
    return rc;
}

static const char *method_name(int m)
{
    static const char *const k[16] = {
        "none", "RLE", "LZW", "Huffman", "?4", "LZAH", "FixedHuff", "?7",
        "MW", "?9", "?10", "?11", "?12", "LZ+Huffman", "Installer", "Arsenic" };
    return k[m & 15];
}

/* One fork: decompress `clen` bytes at the file position into o. */
static int unpack(FILE *f, unsigned long clen, int method, Out *o)
{
    In s;
    unsigned long k;
    memset(&s, 0, sizeof s);
    s.f = f;
    s.left = clen;
    switch (method & 15) {
    case 0: for (k = 0; o->left && k < clen; k++) put(o, in_byte(&s)); return 0;
    case 1: sit_rle(&s, o); return 0;
    case 2: return sit_lzw(&s, o);
    case 3: return sit_huff(&s, o);
    case 13: return sit_13(&s, o);
    }
    return -3;
}

/* Finds the archive: at 0, after a MacBinary header, or anywhere in a
 * self-extracting application's data fork. Returns its offset. */
static long find_sit(FILE *f)
{
    unsigned char b[2048 + 16];
    long base = 0;
    size_t n, i;
    rewind(f);
    n = fread(b, 1, 16, f);
    while (n >= 14) {
        for (i = 0; i + 14 <= n; i++) {
            const unsigned char *p = b + i;
            if (be32(p + 10) == 0x724C6175UL &&     /* "rLau" */
                (be32(p) == 0x53495421UL ||         /* "SIT!" */
                 (p[0] == 'S' && p[1] == 'T')))
                return base + (long)i;
        }
        if (base > 8L * 1024 * 1024) break;      /* a SEA keeps it near the start */
        memmove(b, b + n - 13, 13);
        base += (long)(n - 13);
        n = 13 + fread(b + 13, 1, 2048, f);
    }
    return -1;
}

int do_unsit(int argc, char **argv)
{
    char in[SH_PATH_MAX + 1], dir[SH_PATH_MAX + 1], path[SH_PATH_MAX + 1], leaf[64];
    char stackdir[16][SH_PATH_MAX + 1];
    unsigned char h[112];
    int force = 0, list = 0, a = 1, depth = 0, i, nfiles = 0, nbad = 0;
    long base, pos, end;
    FILE *f;
    ShDirEnt e;

    crc_init();
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        for (i = 1; argv[a][i]; i++) {
            if (argv[a][i] == 'f') force = 1;
            else if (argv[a][i] == 'l') list = 1;
            else { a = argc; break; }
        }
    }
    if (a >= argc || argc - a > 2) { sh_out("usage: unsit [-f] [-l] FILE.sit [FOLDER]"); return 2; }
    sh_resolve(argv[a], in, sizeof in);
    if (argc - a == 2) sh_resolve(argv[a + 1], dir, sizeof dir);
    else dirname_of(dir, sizeof dir, in);

    f = shfs_fopen(in, "rb");
    if (!f) { sh_outf("unsit: %s: cannot open\n", argv[a]); return 1; }
    base = find_sit(f);
    if (base < 0) {
        unsigned char s5[8];
        rewind(f);
        if (fread(s5, 1, 8, f) == 8 && !memcmp(s5, "StuffIt ", 8))
            sh_outf("unsit: %s: a StuffIt 5 archive; not supported yet\n", argv[a]);
        else
            sh_outf("unsit: %s: no StuffIt archive in it (an .hqx needs unbinhex first)\n", argv[a]);
        fclose(f);
        return 1;
    }
    if (fseek(f, base, SEEK_SET) || fread(h, 1, 22, f) != 22) goto cut;
    end = base + (long)be32(h + 6);
    pos = base + 22;
    if (!list && shfs_stat(dir, &e) != 0 && shfs_mkdir(dir) != 0) {
        sh_outf("unsit: %s: cannot make the folder\n", dir);
        fclose(f);
        return 1;
    }

    while (pos + 112 <= end) {
        unsigned crc = 0;
        int rm, dm;
        unsigned long rlen, dlen, rclen, dclen;

        if (fseek(f, pos, SEEK_SET) || fread(h, 1, 112, f) != 112) goto cut;
        for (i = 0; i < 110; i++) crc = ibm(crc, h[i]);
        if (crc != be16(h + 110)) { sh_outf("unsit: %s: damaged entry header\n", argv[a]); nbad++; break; }
        pos += 112;
        rm = h[0];
        dm = h[1];
        safe_name(leaf, h + 3, h[2] > 31 ? 31 : h[2]);

        if ((rm & 0x6F) == 0x20 || (dm & 0x6F) == 0x20) {          /* folder start */
            if (depth >= 15) { sh_out("unsit: folders nested too deep"); nbad++; break; }
            snprintf(stackdir[depth++], SH_PATH_MAX + 1, "%s", dir);
            if (join(path, sizeof path, dir, leaf)) { sh_out("unsit: path too long"); nbad++; break; }
            snprintf(dir, sizeof dir, "%s", path);
            if (list) sh_outf("%*s%s/\n", depth * 2 - 2, "", leaf);
            else if (shfs_stat(dir, &e) != 0 && shfs_mkdir(dir) != 0) {
                sh_outf("unsit: %s: cannot make the folder\n", dir);
                nbad++;
                break;
            }
            continue;
        }
        if ((rm & 0x6F) == 0x21 || (dm & 0x6F) == 0x21) {          /* folder end */
            if (depth) snprintf(dir, sizeof dir, "%s", stackdir[--depth]);
            continue;
        }

        rlen = be32(h + 84); dlen = be32(h + 88);
        rclen = be32(h + 92); dclen = be32(h + 96);
        if (join(path, sizeof path, dir, leaf) && !list) {
            sh_outf("unsit: %s: path too long; skipped\n", leaf);
            nbad++;
            pos += (long)(rclen + dclen);
            continue;
        }
        if (list) {
            sh_outf("%*s%-31s %.4s/%.4s %8lu+%-7lu %s/%s\n", depth * 2, "", leaf,
                    (char *)h + 66, (char *)h + 70, dlen, rlen,
                    method_name(dm), method_name(rm));
            pos += (long)(rclen + dclen);
            continue;
        }
        if ((rm | dm) & 0x80) {
            sh_outf("unsit: %s: encrypted; skipped\n", path);
            nbad++;
        } else if (!force && shfs_stat(path, &e) == 0) {
            sh_outf("unsit: %s exists; -f replaces it\n", path);
            nbad++;
        } else {
            Out o;
            int bad = 0, r = 0, fork;
            for (fork = 0; fork < 2 && !bad; fork++) {        /* data first: it makes the file */
                int m = fork ? rm : dm;
                unsigned long ulen = fork ? rlen : dlen, clen = fork ? rclen : dclen;
                unsigned want = be16(h + (fork ? 100 : 102));
                long at = pos + (fork ? 0 : (long)rclen);
                if (fseek(f, at, SEEK_SET)) { bad = 1; break; }
                if (out_open(&o, path, fork, ulen, 1)) {
                    if (fork) { sh_outf("unsit: %s: no resource fork here; kept the data fork only\n", path); continue; }
                    sh_outf("unsit: %s: cannot write\n", path);
                    bad = 1;
                    break;
                }
                r = unpack(f, clen, m, &o);
                if (out_close(&o)) { sh_outf("unsit: %s: write failed (disk full?)\n", path); bad = 1; }
                else if (r == -3) { sh_outf("unsit: %s: method %d (%s) not supported\n", path, m & 15, method_name(m)); bad = 1; }
                else if (r == -2) { sh_outf("unsit: %s: not enough memory\n", path); bad = 1; }
                else if (r || o.left || o.crc != want) {
                    sh_outf("unsit: %s: %s fork damaged\n", path, fork ? "resource" : "data");
                    bad = 1;
                }
            }
            if (!bad) {
                set_info(path, h + 66, be16(h + 74));
                nfiles++;
            } else nbad++;
        }
        pos += (long)(rclen + dclen);
    }
    fclose(f);
    if (!list) sh_outf("unsit: %d file%s into %s%s\n", nfiles, nfiles == 1 ? "" : "s", dir,
                       nbad ? "; some were not unpacked" : "");
    return nbad ? 1 : 0;
cut:
    fclose(f);
    sh_outf("unsit: %s: cut short\n", argv[a]);
    return 1;
}
