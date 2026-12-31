/*
 * sshd.c -- SSH-2 transport, login and session channel (RFC 4253,
 * 4252, 4254), with the algorithms in sshd.h.
 *
 * Work is done in two places:
 *
 *   pump()       moves bytes and handles packets. Handlers only record
 *                what was asked (queue input, note a request); they
 *                never run commands, so pump() can be called again
 *                from inside a command while its output waits.
 *   sshd_poll()  the top level: runs queued commands and lines, and
 *                the SFTP server, when no command is running.
 */
#include <string.h>
#include <stdio.h>
#include "sshd.h"
#include "sshnet.h"
#include "sshcrypto.h"
#include "monocypher.h"
#ifdef SSHD_SFTP
#include "sftp.h"
#endif

#define RXCAP   8192            /* largest packet a client sends us */
#define TXCAP   8192
#define PAYCAP  4608            /* one outgoing payload */
#define WINDOW  8192            /* channel window = input queue size */
#define MAXPKT  4096            /* largest channel data we accept */
#define OUTCHUNK 4096           /* largest channel data we send */
#define GRACE   120             /* seconds to log in */

enum {
    MSG_DISCONNECT = 1, MSG_IGNORE, MSG_UNIMPLEMENTED, MSG_DEBUG,
    MSG_SERVICE_REQUEST, MSG_SERVICE_ACCEPT,
    MSG_KEXINIT = 20, MSG_NEWKEYS,
    MSG_KEX_INIT = 30, MSG_KEX_REPLY,
    MSG_USERAUTH_REQUEST = 50, MSG_USERAUTH_FAILURE, MSG_USERAUTH_SUCCESS,
    MSG_USERAUTH_PK_OK = 60,
    MSG_GLOBAL_REQUEST = 80, MSG_REQUEST_SUCCESS, MSG_REQUEST_FAILURE,
    MSG_CHANNEL_OPEN = 90, MSG_CHANNEL_OPEN_CONFIRMATION,
    MSG_CHANNEL_OPEN_FAILURE, MSG_CHANNEL_WINDOW_ADJUST, MSG_CHANNEL_DATA,
    MSG_CHANNEL_EXTENDED_DATA, MSG_CHANNEL_EOF, MSG_CHANNEL_CLOSE,
    MSG_CHANNEL_REQUEST, MSG_CHANNEL_SUCCESS, MSG_CHANNEL_FAILURE
};

enum { MODE_NONE, MODE_SHELL, MODE_EXEC, MODE_SFTP };
enum { CIPH_NONE, CIPH_CHACHA, CIPH_AES128, CIPH_AES256 };
enum { MAC_NONE, MAC_HMAC, MAC_ETM };

/* One direction's keys. chacha20-poly1305 for clients that have it,
 * AES-CTR with HMAC-SHA256 for those that do not (paramiko, JSch). */
typedef struct {
    int ciph, mac;
    unsigned char key[64];      /* chacha20-poly1305: main key, header key */
    aes_ctx aes;
    unsigned char ctr[16], ks[16];
    int ksoff;
    unsigned char mackey[32];
} Dir;
enum { KEX_MLKEM = 1, KEX_CURVE };

static const char VERSION[] = "SSH-2.0-MacShell_1.0";

static SshdConfig gCfg;
static int gListening;
static unsigned long gLastAccept;      /* one new connection a second */

static unsigned char rx[RXCAP];
static int rxlen;
static unsigned char tx[TXCAP];
static int txlen;
static unsigned char pay[PAYCAP];
static int pn;
static unsigned char inq[WINDOW];
static int inqlen;

static struct {
    int up, dead, version_done;
    char vc[256];
    int vclen;
    unsigned char is[400];      /* our KEXINIT payload, for the hash */
    int islen;
    int kexinit_sent, in_kex, kex_alg, strict, kex_done;
    sha256_ctx hctx;
    unsigned char sid[32];
    Dir in, out, next_in;       /* next_in: from the client's NEWKEYS on */
    int neg_ciph[2], neg_mac[2];        /* chosen: [0] client to server */
    int keys_ready, skip_guess;
    unsigned long seq_in, seq_out;
    int service, authed, fails;
    char user[64];
    int chan, eof_in, closed_out;
    unsigned long lid;                  /* our id for the channel */
    unsigned long rchan, rwin, rmax, lwin, credit;
    int pty, mode, started, exec_pending, running, interrupted, ended;
    int cmd_len;                /* the exec command as sent, before any cut */
    char cmd[1024];             /* MacShell takes 1023 */
    unsigned long t0;
} c;

/* ---- small helpers ---- */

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

static void logf_(const char *a, const char *b)
{
    char m[160];
    snprintf(m, sizeof m, "%.40s%.110s", a, b ? b : "");
    sshd_app_log(m);
}

static int p_ok;
static void p_begin(int type) { pn = 0; p_ok = 1; pay[pn++] = (unsigned char)type; }
static void p_raw(const void *d, int n)
{
    if (pn + n > PAYCAP) { p_ok = 0; return; }
    memcpy(pay + pn, d, n);
    pn += n;
}
static void p_byte(int b) { unsigned char x = (unsigned char)b; p_raw(&x, 1); }
static void p_u32(unsigned long v) { unsigned char b[4]; put32(b, v); p_raw(b, 4); }
static void p_str(const void *d, int n) { p_u32(n); p_raw(d, n); }
static void p_cstr(const char *s) { p_str(s, (int)strlen(s)); }

typedef struct { const unsigned char *p; int n, bad; } rd;

static int r_byte(rd *r)
{
    if (r->n < 1) { r->bad = 1; return 0; }
    r->n--;
    return *r->p++;
}

static unsigned long r_u32(rd *r)
{
    unsigned long v;
    if (r->n < 4) { r->bad = 1; r->n = 0; return 0; }
    v = be32(r->p);
    r->p += 4;
    r->n -= 4;
    return v;
}

static const unsigned char *r_str(rd *r, int *len)
{
    unsigned long n = r_u32(r);
    const unsigned char *p = r->p;
    if (r->bad || n > (unsigned long)r->n) { r->bad = 1; r->n = 0; *len = 0; return (const unsigned char *)""; }
    r->p += n;
    r->n -= (int)n;
    *len = (int)n;
    return p;
}

static int r_is(rd *r, const char *s)
{
    int n;
    const unsigned char *p = r_str(r, &n);
    return !r->bad && n == (int)strlen(s) && !memcmp(p, s, n);
}

static void r_cstr(rd *r, char *out, int cap)
{
    int n;
    const unsigned char *p = r_str(r, &n);
    if (n >= cap) n = cap - 1;
    memcpy(out, p, n);
    out[n] = 0;
}

/* Is `name` in the comma-separated list p[0..n)? */
static int in_list(const unsigned char *p, int n, const char *name)
{
    int len = (int)strlen(name), i = 0;
    while (i <= n) {
        int j = i;
        while (j < n && p[j] != ',') j++;
        if (j - i == len && !memcmp(p + i, name, len))
            return 1;
        i = j + 1;
    }
    return 0;
}

/* Is `name` the first in the list? */
static int first_is(const unsigned char *p, int n, const char *name)
{
    int len = (int)strlen(name);
    return n >= len && !memcmp(p, name, len) && (n == len || p[len] == ',');
}

/* First name in the client's list that we have, from `ours`. */
static const char *choose(const unsigned char *p, int n, const char *const *ours)
{
    int i = 0;
    while (i < n) {
        int j = i, k;
        while (j < n && p[j] != ',') j++;
        for (k = 0; ours[k]; k++)
            if ((int)strlen(ours[k]) == j - i && !memcmp(p + i, ours[k], j - i))
                return ours[k];
        i = j + 1;
    }
    return NULL;
}

/* ---- base64, for keys in config files ---- */

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64enc(char *out, int cap, const unsigned char *p, int n, int pad)
{
    int o = 0, i;
    for (i = 0; i < n; i += 3) {
        unsigned long v = (unsigned long)p[i] << 16 |
                          (i + 1 < n ? (unsigned long)p[i+1] << 8 : 0) |
                          (i + 2 < n ? p[i+2] : 0);
        int k, outn = n - i >= 3 ? 4 : n - i + 1;
        for (k = 0; k < 4; k++) {
            if (o + 1 >= cap) break;
            if (k < outn) out[o++] = B64[v >> (18 - 6 * k) & 63];
            else if (pad) out[o++] = '=';
        }
    }
    out[o] = 0;
    return o;
}

static int b64dec(unsigned char *out, int cap, const char *s)
{
    unsigned long v = 0;
    int bits = 0, o = 0;
    for (; *s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n'; s++) {
        const char *q = strchr(B64, *s);
        if (*s == '=') break;
        if (!q) return -1;
        v = v << 6 | (unsigned long)(q - B64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= cap) return -1;
            out[o++] = (unsigned char)(v >> bits);
        }
    }
    return o;
}

static int key_blob(unsigned char *out, const unsigned char pub[32])
{
    put32(out, 11); memcpy(out + 4, "ssh-ed25519", 11);
    put32(out + 15, 32); memcpy(out + 19, pub, 32);
    return 51;
}

void sshd_hostkey_line(const unsigned char seed[32], char *out, int cap)
{
    unsigned char pub[32], blob[51], h[32];
    char fp[48];
    int n;

    ed25519_public(pub, seed);
    key_blob(blob, pub);
    n = snprintf(out, cap, "ssh-ed25519 ");
    n += b64enc(out + n, cap - n, blob, 51, 1);
    sha256(h, blob, 51);
    b64enc(fp, sizeof fp, h, 32, 0);
    snprintf(out + n, cap - n, " (SHA256:%s)", fp);
}

int sshd_parse_key(const char *line, unsigned char pub[32])
{
    unsigned char blob[64];
    while (*line == ' ' || *line == '\t') line++;
    if (strncmp(line, "ssh-ed25519 ", 12)) return -1;
    line += 12;
    while (*line == ' ') line++;
    if (b64dec(blob, sizeof blob, line) != 51) return -1;
    if (be32(blob) != 11 || memcmp(blob + 4, "ssh-ed25519", 11) || be32(blob + 15) != 32)
        return -1;
    memcpy(pub, blob + 19, 32);
    return 0;
}

/* ---- MacRoman <-> UTF-8 ---- */

static const unsigned short MACROMAN[128] = {
    0x00c4, 0x00c5, 0x00c7, 0x00c9, 0x00d1, 0x00d6, 0x00dc, 0x00e1,
    0x00e0, 0x00e2, 0x00e4, 0x00e3, 0x00e5, 0x00e7, 0x00e9, 0x00e8,
    0x00ea, 0x00eb, 0x00ed, 0x00ec, 0x00ee, 0x00ef, 0x00f1, 0x00f3,
    0x00f2, 0x00f4, 0x00f6, 0x00f5, 0x00fa, 0x00f9, 0x00fb, 0x00fc,
    0x2020, 0x00b0, 0x00a2, 0x00a3, 0x00a7, 0x2022, 0x00b6, 0x00df,
    0x00ae, 0x00a9, 0x2122, 0x00b4, 0x00a8, 0x2260, 0x00c6, 0x00d8,
    0x221e, 0x00b1, 0x2264, 0x2265, 0x00a5, 0x00b5, 0x2202, 0x2211,
    0x220f, 0x03c0, 0x222b, 0x00aa, 0x00ba, 0x03a9, 0x00e6, 0x00f8,
    0x00bf, 0x00a1, 0x00ac, 0x221a, 0x0192, 0x2248, 0x2206, 0x00ab,
    0x00bb, 0x2026, 0x00a0, 0x00c0, 0x00c3, 0x00d5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201c, 0x201d, 0x2018, 0x2019, 0x00f7, 0x25ca,
    0x00ff, 0x0178, 0x2044, 0x20ac, 0x2039, 0x203a, 0xfb01, 0xfb02,
    0x2021, 0x00b7, 0x201a, 0x201e, 0x2030, 0x00c2, 0x00ca, 0x00c1,
    0x00cb, 0x00c8, 0x00cd, 0x00ce, 0x00cf, 0x00cc, 0x00d3, 0x00d4,
    0xf8ff, 0x00d2, 0x00da, 0x00db, 0x00d9, 0x0131, 0x02c6, 0x02dc,
    0x00af, 0x02d8, 0x02d9, 0x02da, 0x00b8, 0x02dd, 0x02db, 0x02c7
};

static int to_utf8(unsigned char *o, unsigned b)
{
    unsigned u = MACROMAN[b - 128];
    if (u < 0x800) { o[0] = (unsigned char)(0xc0 | u >> 6); o[1] = (unsigned char)(0x80 | (u & 63)); return 2; }
    o[0] = (unsigned char)(0xe0 | u >> 12);
    o[1] = (unsigned char)(0x80 | (u >> 6 & 63));
    o[2] = (unsigned char)(0x80 | (u & 63));
    return 3;
}

static int from_unicode(unsigned long u)
{
    int i;
    if (u < 128) return (int)u;
    for (i = 0; i < 128; i++)
        if (MACROMAN[i] == u) return 128 + i;
    return '?';
}

/* File names for SFTP: MacRoman in the shell, UTF-8 on the wire. */
int sshd_name_to_utf8(char *out, int cap, const char *in)
{
    int o = 0;
    for (; *in && o < cap - 4; in++) {
        unsigned b = (unsigned char)*in;
        if (b >= 0x80 && gCfg.macroman) o += to_utf8((unsigned char *)out + o, b);
        else out[o++] = (char)b;
    }
    out[o] = 0;
    return o;
}

void sshd_name_from_utf8(char *out, int cap, const char *in, int n)
{
    int o = 0, i = 0;
    while (i < n && o < cap - 1) {
        unsigned b = (unsigned char)in[i++];
        if (b >= 0xc0 && b < 0xf8 && gCfg.macroman) {
            int left = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : 1;
            unsigned long u = b & (0x3f >> left);
            while (left-- && i < n && ((unsigned char)in[i] & 0xc0) == 0x80)
                u = u << 6 | ((unsigned char)in[i++] & 63);
            out[o++] = (char)from_unicode(u);
        } else {
            out[o++] = (char)b;
        }
    }
    out[o] = 0;
}

static void line_reset(void);

/* ---- packets ---- */

static void tx_flush(void)
{
    int n;
    if (!txlen || c.dead) return;
    n = net_send(tx, txlen);
    if (n < 0) { c.dead = 1; txlen = 0; return; }
    if (n > 0) {
        memmove(tx, tx + n, txlen - n);
        txlen -= n;
    }
}

static void nonce_of(unsigned char n[8], unsigned long seq)
{
    memset(n, 0, 4);
    put32(n + 4, seq);
}

static void ctr_xor(Dir *d, unsigned char *p, int n)
{
    while (n--) {
        if (d->ksoff == 16) {
            int j;
            aes_block(&d->aes, d->ks, d->ctr);
            for (j = 15; j >= 0 && ++d->ctr[j] == 0; j--) ;
            d->ksoff = 0;
        }
        *p++ ^= d->ks[d->ksoff++];
    }
}

/* Sends the payload in pay[0..pn). */
static void send_packet(void)
{
    int padlen, len, total;
    unsigned char *p;

    int bs = c.out.ciph >= CIPH_AES128 ? 16 : 8, maclen = 0;
    /* chacha20-poly1305 and EtM leave the length out of the blocks */
    int lenout = c.out.ciph == CIPH_CHACHA || c.out.mac == MAC_ETM;

    if (c.dead || !p_ok) return;
    padlen = bs - (1 + pn + (lenout ? 0 : 4)) % bs;
    if (padlen < 4) padlen += bs;
    len = 1 + pn + padlen;
    if (c.out.ciph == CIPH_CHACHA) maclen = 16;
    else if (c.out.mac) maclen = 32;
    total = 4 + len + maclen;
    while (TXCAP - txlen < total && !c.dead) {
        tx_flush();
        if (TXCAP - txlen < total) sshd_app_yield();
    }
    if (c.dead) return;
    p = tx + txlen;
    put32(p, len);
    p[4] = (unsigned char)padlen;
    memcpy(p + 5, pay, pn);
    sshd_random(p + 5 + pn, padlen);
    if (c.out.ciph == CIPH_CHACHA) {
        unsigned char nonce[8], polykey[32];
        nonce_of(nonce, c.seq_out);
        crypto_chacha20_djb(p, p, 4, c.out.key + 32, nonce, 0);
        crypto_chacha20_djb(p + 4, p + 4, len, c.out.key, nonce, 1);
        memset(polykey, 0, 32);
        crypto_chacha20_djb(polykey, polykey, 32, c.out.key, nonce, 0);
        crypto_poly1305(p + 4 + len, p, 4 + len, polykey);
    } else if (c.out.ciph) {
        unsigned char seq[4];
        put32(seq, c.seq_out);
        if (c.out.mac == MAC_ETM) {
            ctr_xor(&c.out, p + 4, len);
            hmac_sha256(p + 4 + len, c.out.mackey, seq, 4, p, 4 + len);
        } else {
            hmac_sha256(p + 4 + len, c.out.mackey, seq, 4, p, 4 + len);
            ctr_xor(&c.out, p, 4 + len);
        }
    }
    txlen += total;
    c.seq_out = (c.seq_out + 1) & 0xffffffffUL;
    tx_flush();
}

static void disconnect(int reason, const char *msg)
{
    /* No binary packet before the version lines are swapped: the
     * client would read it as garbage. */
    if (!c.dead && c.version_done) {
        p_begin(MSG_DISCONNECT);
        p_u32(reason);
        p_cstr(msg);
        p_cstr("");
        send_packet();
        tx_flush();
    }
    logf_("disconnect: ", msg);
    c.dead = 1;
}

/* ---- key exchange ---- */

static void send_kexinit(void)
{
    p_begin(MSG_KEXINIT);
    {
        unsigned char cookie[16];
        sshd_random(cookie, 16);
        p_raw(cookie, 16);
    }
    p_cstr("mlkem768x25519-sha256,curve25519-sha256,curve25519-sha256@libssh.org,kex-strict-s-v00@openssh.com");
    p_cstr("ssh-ed25519");
    p_cstr("chacha20-poly1305@openssh.com,aes256-ctr,aes128-ctr");
    p_cstr("chacha20-poly1305@openssh.com,aes256-ctr,aes128-ctr");
    p_cstr("hmac-sha2-256-etm@openssh.com,hmac-sha2-256");      /* AES-CTR only */
    p_cstr("hmac-sha2-256-etm@openssh.com,hmac-sha2-256");
    p_cstr("none");
    p_cstr("none");
    p_cstr("");
    p_cstr("");
    p_byte(0);
    p_u32(0);
    memcpy(c.is, pay, pn);
    c.islen = pn;
    send_packet();
    c.kexinit_sent = 1;
    c.in_kex = 1;
}

static void hash_str(const void *p, int n)
{
    unsigned char l[4];
    put32(l, n);
    sha256_update(&c.hctx, l, 4);
    sha256_update(&c.hctx, p, n);
}

static void got_kexinit(const unsigned char *p, int n)
{
    static const char *const kexes[] = {
        "mlkem768x25519-sha256", "curve25519-sha256", "curve25519-sha256@libssh.org", NULL };
    static const char *const hk[] = { "ssh-ed25519", NULL };
    static const char *const ciph[] = {
        "chacha20-poly1305@openssh.com", "aes256-ctr", "aes128-ctr", NULL };
    static const char *const macs[] = {
        "hmac-sha2-256-etm@openssh.com", "hmac-sha2-256", NULL };
    static const char *const comp[] = { "none", NULL };
    rd r;
    const unsigned char *l;
    int ln, i, guess_ok;
    const char *k;

    if (!c.kexinit_sent)
        send_kexinit();
    r.p = p + 17; r.n = n - 17; r.bad = 0;
    l = r_str(&r, &ln);
    k = choose(l, ln, kexes);
    if (!k) { disconnect(3, "no common key exchange"); return; }
    c.kex_alg = !strcmp(k, "mlkem768x25519-sha256") ? KEX_MLKEM : KEX_CURVE;
    if (!c.kex_done)
        c.strict = in_list(l, ln, "kex-strict-c-v00@openssh.com");
    guess_ok = first_is(l, ln, k);
    l = r_str(&r, &ln);
    if (!choose(l, ln, hk)) { disconnect(3, "no common host key type"); return; }
    guess_ok = guess_ok && first_is(l, ln, "ssh-ed25519");
    for (i = 0; i < 2; i++) {
        const char *x;
        l = r_str(&r, &ln);
        x = choose(l, ln, ciph);
        if (!x) { disconnect(3, "no common cipher"); return; }
        c.neg_ciph[i] = x == ciph[0] ? CIPH_CHACHA : x == ciph[1] ? CIPH_AES256 : CIPH_AES128;
    }
    for (i = 0; i < 2; i++) {
        const char *x;
        l = r_str(&r, &ln);
        x = choose(l, ln, macs);
        c.neg_mac[i] = c.neg_ciph[i] == CIPH_CHACHA ? MAC_NONE :   /* it has its own */
                       x == macs[0] ? MAC_ETM : x == macs[1] ? MAC_HMAC : -1;
        if (c.neg_mac[i] < 0) { disconnect(3, "no common MAC"); return; }
    }
    for (i = 0; i < 2; i++) {
        l = r_str(&r, &ln);
        if (!choose(l, ln, comp)) { disconnect(3, "no common compression"); return; }
    }
    r_str(&r, &ln);                     /* languages */
    r_str(&r, &ln);
    /* A client may send its key exchange packet before seeing ours,
     * guessing our choice; a wrong guess is dropped (RFC 4253 7). */
    c.skip_guess = r_byte(&r) && !guess_ok;
    if (r.bad) { disconnect(2, "bad KEXINIT"); return; }

    sha256_init(&c.hctx);
    hash_str(c.vc, c.vclen);
    hash_str(VERSION, (int)strlen(VERSION));
    hash_str(p, n);
    hash_str(c.is, c.islen);
}

static void derive(unsigned char out[64], const unsigned char *kenc, int kn,
                   const unsigned char h[32], char letter)
{
    sha256_ctx s;
    sha256_init(&s);
    sha256_update(&s, kenc, kn);
    sha256_update(&s, h, 32);
    sha256_update(&s, &letter, 1);
    sha256_update(&s, c.sid, 32);
    sha256_final(&s, out);
    sha256_init(&s);
    sha256_update(&s, kenc, kn);
    sha256_update(&s, h, 32);
    sha256_update(&s, out, 32);
    sha256_final(&s, out + 32);
}

/* Keys for one direction from K and H: letters iv, key, mac. */
static void setup_dir(Dir *d, int ciph, int mac, const unsigned char *kenc, int kn,
                      const unsigned char h[32], char ivl, char keyl, char macl)
{
    unsigned char t[64];

    memset(d, 0, sizeof *d);
    d->ciph = ciph;
    d->mac = mac;
    if (ciph == CIPH_CHACHA) {
        derive(d->key, kenc, kn, h, keyl);
        return;
    }
    derive(t, kenc, kn, h, ivl);
    memcpy(d->ctr, t, 16);
    d->ksoff = 16;
    derive(t, kenc, kn, h, keyl);
    aes_init(&d->aes, t, ciph == CIPH_AES256 ? 256 : 128);
    derive(t, kenc, kn, h, macl);
    memcpy(d->mackey, t, 32);
    crypto_wipe(t, sizeof t);
}

static void credit_window(int n);
static unsigned char gQs[MLKEM768_CT_BYTES + 32];

static void got_kex_init(const unsigned char *p, int n)
{
    rd r;
    const unsigned char *q;
    int qn, qsn, kn = 0, i;
    unsigned char sec[32], pub[32], shared[32], kenc[40], h[32];
    unsigned char hpub[32], blob[51], sig[64], sigblob[83];
    unsigned char zero = 0;
    unsigned char kenc_saved[40];

    r.p = p; r.n = n; r.bad = 0;
    q = r_str(&r, &qn);
    if (r.bad || qn != (c.kex_alg == KEX_MLKEM ? MLKEM768_EK_BYTES + 32 : 32)) {
        disconnect(3, "bad key exchange value");
        return;
    }
    sshd_random(sec, 32);
    crypto_x25519_public_key(pub, sec);
    crypto_x25519(shared, sec, q + qn - 32);
    crypto_wipe(sec, 32);
    for (i = 0; i < 32; i++) zero |= shared[i];
    if (!zero) { disconnect(3, "bad curve25519 key"); return; }

    if (c.kex_alg == KEX_MLKEM) {
        unsigned char m[32], kpq[32];
        sha256_ctx s;
        sshd_random(m, 32);
        if (mlkem768_encaps(gQs, kpq, q, m)) { disconnect(3, "bad ML-KEM key"); return; }
        memcpy(gQs + MLKEM768_CT_BYTES, pub, 32);
        qsn = MLKEM768_CT_BYTES + 32;
        sha256_init(&s);
        sha256_update(&s, kpq, 32);
        sha256_update(&s, shared, 32);
        put32(kenc, 32);
        sha256_final(&s, kenc + 4);     /* K is a string */
        kn = 36;
        crypto_wipe(m, 32);
        crypto_wipe(kpq, 32);
    } else {
        int start = 0;
        memcpy(gQs, pub, 32);
        qsn = 32;
        while (start < 32 && !shared[start]) start++;   /* K is an mpint */
        kn = 32 - start;
        if (shared[start] & 0x80) {
            put32(kenc, kn + 1);
            kenc[4] = 0;
            memcpy(kenc + 5, shared + start, kn);
            kn += 5;
        } else {
            put32(kenc, kn);
            memcpy(kenc + 4, shared + start, kn);
            kn += 4;
        }
    }
    crypto_wipe(shared, 32);

    ed25519_public(hpub, gCfg.hostkey);
    key_blob(blob, hpub);
    hash_str(blob, 51);
    hash_str(q, qn);
    hash_str(gQs, qsn);
    sha256_update(&c.hctx, kenc, kn);
    sha256_final(&c.hctx, h);
    if (!c.kex_done)
        memcpy(c.sid, h, 32);

    ed25519_sign(sig, gCfg.hostkey, hpub, h, 32);
    put32(sigblob, 11); memcpy(sigblob + 4, "ssh-ed25519", 11);
    put32(sigblob + 15, 64); memcpy(sigblob + 19, sig, 64);

    p_begin(MSG_KEX_REPLY);
    p_str(blob, 51);
    p_str(gQs, qsn);
    p_str(sigblob, 83);
    send_packet();

    /* used from the client's NEWKEYS on */
    setup_dir(&c.next_in, c.neg_ciph[0], c.neg_mac[0], kenc, kn, h, 'A', 'C', 'E');
    memcpy(kenc_saved, kenc, kn);
    crypto_wipe(kenc, sizeof kenc);
    c.keys_ready = 1;

    p_begin(MSG_NEWKEYS);               /* still under the old keys */
    send_packet();
    setup_dir(&c.out, c.neg_ciph[1], c.neg_mac[1], kenc_saved, kn, h, 'B', 'D', 'F');
    crypto_wipe(kenc_saved, sizeof kenc_saved);
    if (c.strict) c.seq_out = 0;
    c.in_kex = 0;
    c.kexinit_sent = 0;
    credit_window(0);                   /* any window held back meanwhile */
}

static void got_newkeys(void)
{
    if (!c.keys_ready) { disconnect(2, "NEWKEYS before key exchange"); return; }
    c.in = c.next_in;
    crypto_wipe(&c.next_in, sizeof c.next_in);
    c.keys_ready = 0;
    if (c.strict) c.seq_in = 0;
    if (!c.kex_done) logf_("keys agreed", NULL);
    c.kex_done = 1;
}

/* ---- login ---- */

static void auth_fail(void)
{
    p_begin(MSG_USERAUTH_FAILURE);
    if (gCfg.nkeys && gCfg.password && *gCfg.password) p_cstr("publickey,password");
    else if (gCfg.nkeys) p_cstr("publickey");
    else p_cstr("password");
    p_byte(0);
    send_packet();
}

static void auth_ok(const char *how)
{
    char m[120];
    p_begin(MSG_USERAUTH_SUCCESS);
    send_packet();
    c.authed = 1;
    snprintf(m, sizeof m, "login %s (%s)", c.user, how);
    sshd_app_log(m);
}

static int find_key(const unsigned char pub[32])
{
    int i;
    for (i = 0; i < gCfg.nkeys; i++)
        if (!crypto_verify32(gCfg.keys[i], pub)) return 1;
    return 0;
}

static void got_userauth(const unsigned char *p, int n)
{
    rd r;
    char service[32], method[32];

    r.p = p; r.n = n; r.bad = 0;
    r_cstr(&r, c.user, sizeof c.user);
    r_cstr(&r, service, sizeof service);
    r_cstr(&r, method, sizeof method);
    if (r.bad || strcmp(service, "ssh-connection")) { disconnect(2, "bad login request"); return; }

    if (!strcmp(method, "password") && gCfg.password && *gCfg.password) {
        char pw[128];
        int ln, i;
        unsigned diff;
        const unsigned char *q;
        r_byte(&r);
        q = r_str(&r, &ln);
        if (ln >= (int)sizeof pw) ln = sizeof pw - 1;
        memcpy(pw, q, ln);
        pw[ln] = 0;
        /* a pasted password may bring its line end along; a password
         * in the settings file cannot hold one */
        while (ln > 0 && (pw[ln - 1] == '\r' || pw[ln - 1] == '\n')) pw[--ln] = 0;
        diff = (unsigned)(strlen(pw) ^ strlen(gCfg.password));
        for (i = 0; pw[i] && gCfg.password[i]; i++)
            diff |= (unsigned char)(pw[i] ^ gCfg.password[i]);
        crypto_wipe(pw, sizeof pw);
        if (!r.bad && !diff) { auth_ok("password"); return; }
        {
            char m[120];        /* the length helps find typing and paste trouble */
            snprintf(m, sizeof m, "failed password for %s (%d characters)", c.user, ln);
            sshd_app_log(m);
        }
        c.fails++;
    } else if (!strcmp(method, "publickey") && gCfg.nkeys) {
        int hassig = r_byte(&r), bn, sn;
        const unsigned char *blob, *sigb;
        rd b;
        if (!r_is(&r, "ssh-ed25519")) { auth_fail(); return; }
        blob = r_str(&r, &bn);
        b.p = blob; b.n = bn; b.bad = 0;
        if (!r_is(&b, "ssh-ed25519") || bn != 51 || be32(blob + 15) != 32 || !find_key(blob + 19)) {
            auth_fail();
            return;
        }
        if (!hassig) {
            p_begin(MSG_USERAUTH_PK_OK);
            p_cstr("ssh-ed25519");
            p_str(blob, bn);
            send_packet();
            return;
        }
        sigb = r_str(&r, &sn);
        b.p = sigb; b.n = sn; b.bad = 0;
        if (!r.bad && r_is(&b, "ssh-ed25519") && sn == 83 && be32(sigb + 15) == 64) {
            /* signed: string session id, then the request up to the signature */
            static unsigned char msg[400];
            int mn = 0, reqlen = (int)(sigb - 4 - p);
            if (36 + 1 + reqlen <= (int)sizeof msg) {
                put32(msg, 32); memcpy(msg + 4, c.sid, 32); mn = 36;
                msg[mn++] = MSG_USERAUTH_REQUEST;
                memcpy(msg + mn, p, reqlen);
                mn += reqlen;
                if (!ed25519_verify(sigb + 19, blob + 19, msg, mn)) { auth_ok("key"); return; }
            }
        }
        logf_("bad key signature for ", c.user);
        c.fails++;
    }
    if (c.fails >= 6) { disconnect(14, "too many failed logins"); return; }
    auth_fail();
}

/* ---- channel ---- */

static void chan_reply(int ok)
{
    p_begin(ok ? MSG_CHANNEL_SUCCESS : MSG_CHANNEL_FAILURE);
    p_u32(c.rchan);
    send_packet();
}

static void got_channel_request(const unsigned char *p, int n)
{
    rd r;
    char type[40];
    int want;

    r.p = p; r.n = n; r.bad = 0;
    r_u32(&r);
    r_cstr(&r, type, sizeof type);
    want = r_byte(&r);
    if (r.bad || !c.chan) return;
    if (!strcmp(type, "pty-req")) {
        c.pty = 1;
        if (want) chan_reply(1);
    } else if (c.mode == MODE_NONE && !strcmp(type, "shell")) {
        c.mode = MODE_SHELL;
        if (want) chan_reply(1);
    } else if (c.mode == MODE_NONE && !strcmp(type, "exec")) {
        {
            int n;
            const unsigned char *p = r_str(&r, &n);
            c.cmd_len = n;              /* kept to refuse a long one, not cut it */
            if (n >= (int)sizeof c.cmd) n = 0;
            sshd_name_from_utf8(c.cmd, sizeof c.cmd, (const char *)p, n);
        }
        c.mode = MODE_EXEC;
        c.exec_pending = 1;
        if (want) chan_reply(1);
#ifdef SSHD_SFTP
    } else if (c.mode == MODE_NONE && !strcmp(type, "subsystem") && r_is(&r, "sftp")) {
        c.mode = MODE_SFTP;
        if (want) chan_reply(1);
        sftp_begin();
#endif
    } else if (!strcmp(type, "window-change") || !strcmp(type, "signal") ||
               !strcmp(type, "break")) {
        if (want) chan_reply(1);
    } else if (want) {
        chan_reply(0);
    }
}

static void got_data(const unsigned char *p, int n)
{
    rd r;
    int ln;
    const unsigned char *d;

    r.p = p; r.n = n; r.bad = 0;
    r_u32(&r);
    d = r_str(&r, &ln);
    if (r.bad || !c.chan) return;
    if ((unsigned long)ln > c.lwin || inqlen + ln > WINDOW) {
        disconnect(2, "client overran the window");
        return;
    }
    c.lwin -= ln;
    if (c.mode == MODE_SHELL && c.running) {
        int i;
        for (i = 0; i < ln; i++)
            if (d[i] == 3) c.interrupted = 1;
    }
    memcpy(inq + inqlen, d, ln);
    inqlen += ln;
}

static void handle(const unsigned char *p, int n)
{
    int type = p[0];
    rd r;

    r.p = p + 1; r.n = n - 1; r.bad = 0;
    if (c.strict && !c.kex_done && type != MSG_KEXINIT && type != MSG_KEX_INIT &&
        type != MSG_NEWKEYS && type != MSG_DISCONNECT) {
        disconnect(2, "unexpected message during key exchange");
        return;
    }
    switch (type) {
    case MSG_DISCONNECT:
        c.dead = 1;
        return;
    case MSG_IGNORE: case MSG_DEBUG: case MSG_UNIMPLEMENTED:
        return;
    case MSG_KEXINIT:
        got_kexinit(p, n);
        return;
    case MSG_KEX_INIT:
        if (c.skip_guess) c.skip_guess = 0;     /* the client guessed wrong */
        else if (c.in_kex) got_kex_init(p + 1, n - 1);
        else disconnect(2, "unexpected key exchange message");
        return;
    case MSG_NEWKEYS:
        got_newkeys();
        return;
    }
    if (!c.kex_done) { disconnect(2, "message before key exchange"); return; }

    if (type == MSG_SERVICE_REQUEST) {
        if (r_is(&r, "ssh-userauth")) {
            c.service = 1;
            p_begin(MSG_SERVICE_ACCEPT);
            p_cstr("ssh-userauth");
            send_packet();
        } else {
            disconnect(7, "service not available");
        }
        return;
    }
    if (type == MSG_USERAUTH_REQUEST) {
        if (!c.service) disconnect(2, "login before service request");
        else if (!c.authed) got_userauth(p + 1, n - 1);
        return;
    }
    if (!c.authed) {
        if (type < 50 || type > 79) disconnect(2, "not logged in");
        return;
    }
    switch (type) {
    case MSG_GLOBAL_REQUEST:
        r_str(&r, &n);
        if (r_byte(&r)) {
            p_begin(MSG_REQUEST_FAILURE);
            send_packet();
        }
        return;
    case MSG_CHANNEL_WINDOW_ADJUST: case MSG_CHANNEL_DATA:
    case MSG_CHANNEL_EXTENDED_DATA: case MSG_CHANNEL_EOF:
    case MSG_CHANNEL_CLOSE: case MSG_CHANNEL_REQUEST:
        /* for a channel that is gone (or never was): ignore */
        if (n < 5 || !c.chan || be32(p + 1) != c.lid) return;
        break;
    }
    switch (type) {
    case MSG_CHANNEL_OPEN: {
        unsigned long sender, win, max;
        int ok = r_is(&r, "session");
        sender = r_u32(&r);
        win = r_u32(&r);
        max = r_u32(&r);
        if (r.bad) return;
        if (ok && c.chan && c.closed_out) {
            /* The last session is over on our side; its CLOSE from the
             * client is still on the way (paramiko opens the next one
             * first). Finish it here; the late CLOSE is ignored by id. */
            if (c.started) {
#ifdef SSHD_SFTP
                if (c.mode == MODE_SFTP) sftp_end();
                else
#endif
                sshd_app_end();
            }
            c.chan = 0;
        }
        if (!ok || c.chan) {
            p_begin(MSG_CHANNEL_OPEN_FAILURE);
            p_u32(sender);
            p_u32(ok ? 1 : 3);
            p_cstr(ok ? "one session at a time" : "only sessions");
            p_cstr("");
            send_packet();
            return;
        }
        c.chan = 1;
        c.lid++;
        c.rchan = sender;
        c.rwin = win;
        c.rmax = max;
        c.lwin = WINDOW;
        c.credit = 0;
        c.mode = MODE_NONE;
        c.pty = c.started = c.eof_in = c.closed_out = c.ended = 0;
        inqlen = 0;
        line_reset();
        p_begin(MSG_CHANNEL_OPEN_CONFIRMATION);
        p_u32(sender);
        p_u32(c.lid);
        p_u32(WINDOW);
        p_u32(MAXPKT);
        send_packet();
        return;
    }
    case MSG_CHANNEL_WINDOW_ADJUST:
        r_u32(&r);
        c.rwin += r_u32(&r);
        return;
    case MSG_CHANNEL_DATA:
        got_data(p + 1, n - 1);
        return;
    case MSG_CHANNEL_EXTENDED_DATA:
        return;
    case MSG_CHANNEL_EOF:
        c.eof_in = 1;
        return;
    case MSG_CHANNEL_CLOSE:
        if (c.chan && !c.closed_out) {
            p_begin(MSG_CHANNEL_CLOSE);
            p_u32(c.rchan);
            send_packet();
        }
        c.chan = 0;
        c.ended = 1;
        return;
    case MSG_CHANNEL_REQUEST:
        got_channel_request(p + 1, n - 1);
        return;
    case MSG_CHANNEL_SUCCESS: case MSG_CHANNEL_FAILURE:
    case MSG_REQUEST_SUCCESS: case MSG_REQUEST_FAILURE:
        return;
    }
    {
        unsigned long seq = (c.seq_in - 1) & 0xffffffffUL;
        p_begin(MSG_UNIMPLEMENTED);
        p_u32(seq);
        send_packet();
    }
}

/* One packet from rx, if complete: 1 = handled, 0 = need more. */
static int rx_packet(void)
{
    unsigned long len;
    int need, padlen;

    if (rxlen < 4) return 0;
    if (c.in.ciph == CIPH_CHACHA) {
        unsigned char nonce[8], l[4];
        nonce_of(nonce, c.seq_in);
        crypto_chacha20_djb(l, rx, 4, c.in.key + 32, nonce, 0);
        len = be32(l);
        if (len < 8 || len + 20 > RXCAP) { disconnect(2, "packet too big"); return 0; }
        need = (int)len + 20;
        if (rxlen < need) return 0;
        {
            unsigned char polykey[32], tag[16];
            memset(polykey, 0, 32);
            crypto_chacha20_djb(polykey, polykey, 32, c.in.key, nonce, 0);
            crypto_poly1305(tag, rx, 4 + len, polykey);
            if (crypto_verify16(tag, rx + 4 + len)) { disconnect(2, "bad packet tag"); return 0; }
        }
        crypto_chacha20_djb(rx + 4, rx + 4, len, c.in.key, nonce, 1);
    } else if (c.in.ciph) {
        unsigned char seq[4], mac[32];
        int etm = c.in.mac == MAC_ETM;
        if (etm) {
            len = be32(rx);
        } else {                        /* decrypt a copy of the length */
            unsigned char l[4], ctr[16], ks[16];
            int off = c.in.ksoff;
            if (rxlen < 16) return 0;
            memcpy(ctr, c.in.ctr, 16); memcpy(ks, c.in.ks, 16);
            memcpy(l, rx, 4);
            ctr_xor(&c.in, l, 4);
            memcpy(c.in.ctr, ctr, 16); memcpy(c.in.ks, ks, 16);
            c.in.ksoff = off;
            len = be32(l);
        }
        if (len < 8 || len + 36 > RXCAP || (len + (etm ? 0 : 4)) % 16) {
            disconnect(2, "bad packet length");
            return 0;
        }
        need = (int)len + 36;
        if (rxlen < need) return 0;
        put32(seq, c.seq_in);
        if (!etm) ctr_xor(&c.in, rx, 4 + (int)len);
        hmac_sha256(mac, c.in.mackey, seq, 4, rx, 4 + len);
        if (crypto_verify32(mac, rx + 4 + len)) { disconnect(2, "bad packet MAC"); return 0; }
        if (etm) ctr_xor(&c.in, rx + 4, (int)len);
    } else {
        len = be32(rx);
        if (len < 8 || len + 4 > RXCAP) { disconnect(2, "packet too big"); return 0; }
        need = (int)len + 4;
        if (rxlen < need) return 0;
    }
    padlen = rx[4];
    c.seq_in = (c.seq_in + 1) & 0xffffffffUL;
    if (padlen < 4 || padlen + 2 > (int)len) {
        disconnect(2, "bad padding");
        return 0;
    }
    {
        unsigned long t = sshd_seconds();
        sshd_rng_stir(&t, sizeof t);
    }
    handle(rx + 5, (int)len - padlen - 1);
    memmove(rx, rx + need, rxlen - need);
    rxlen -= need;
    return 1;
}

static void pump(void)
{
    int n;

    if (!c.up || c.dead) return;
    tx_flush();
    n = net_recv(rx + rxlen, RXCAP - rxlen);
    if (n < 0) { c.dead = 1; return; }
    rxlen += n;
    if (!c.version_done) {
        unsigned char *e = memchr(rx, '\n', rxlen);
        if (!e) {
            if (rxlen > 255) disconnect(2, "bad version line");
            return;
        }
        {
            int ln = (int)(e - rx), consumed = ln + 1;
            if (ln && rx[ln - 1] == '\r') ln--;
            if (ln < 8 || memcmp(rx, "SSH-2.0-", 8)) {
                if (!memcmp(rx, "SSH-", 4)) { disconnect(8, "SSH-2.0 only"); return; }
                memmove(rx, rx + consumed, rxlen - consumed);    /* banner line */
                rxlen -= consumed;
                return;
            }
            memcpy(c.vc, rx, ln);
            c.vclen = ln;
            c.version_done = 1;
            memmove(rx, rx + consumed, rxlen - consumed);
            rxlen -= consumed;
            c.vc[ln] = 0;
            logf_("client ", c.vc);
        }
    }
    while (!c.dead && rx_packet())
        ;
}

/* ---- channel output ---- */

static void credit_window(int n)
{
    c.credit += n;
    if (c.chan && !c.in_kex && c.credit >= WINDOW / 2) {   /* not during a key exchange */
        p_begin(MSG_CHANNEL_WINDOW_ADJUST);
        p_u32(c.rchan);
        p_u32(c.credit);
        send_packet();
        c.lwin += c.credit;
        c.credit = 0;
    }
}

static void inq_take(int n)
{
    memmove(inq, inq + n, inqlen - n);
    inqlen -= n;
    credit_window(n);
}

/* Sends raw bytes on the channel, waiting for window as needed. */
void sshd_send_data(const void *data, int n)
{
    const unsigned char *d = data;
    while (n > 0) {
        unsigned long k = (unsigned long)n;
        while (!c.dead && c.chan && (c.rwin == 0 || c.in_kex)) {
            pump();
            if (c.rwin == 0 || c.in_kex) sshd_app_yield();
        }
        if (c.dead || !c.chan || c.closed_out) return;
        if (k > c.rwin) k = c.rwin;
        if (k > c.rmax) k = c.rmax;
        if (k > OUTCHUNK) k = OUTCHUNK;
        p_begin(MSG_CHANNEL_DATA);
        p_u32(c.rchan);
        p_str(d, (int)k);
        send_packet();
        c.rwin -= k;
        d += k;
        n -= (int)k;
    }
}

static int gCapture;

int sshd_capturing(void) { return gCapture; }
int sshd_interrupted(void) { return c.interrupted; }

/* Asked by long commands between entries. Reads the network at most
 * once a second, so a ^C or a closed connection is seen while the
 * command runs; without this a find over a big disk kept the server
 * busy, and its port closed, long after the client had gone. */
int sshd_should_stop(void)
{
    static unsigned long last;
    unsigned long t;
    if (!c.running) return 0;
    t = sshd_seconds();
    if (t != last) { last = t; pump(); }
    return c.dead || !c.chan || c.interrupted;
}
int sshd_connected(void) { return c.up && c.authed; }

void sshd_write(const char *s, size_t n)
{
    unsigned char buf[512];
    int o = 0;
    while (n--) {
        unsigned char b = (unsigned char)*s++;
        if (o > (int)sizeof buf - 4) {
            sshd_send_data(buf, o);
            o = 0;
        }
        if (b == '\n' && c.pty) {
            buf[o++] = '\r';
            buf[o++] = '\n';
        } else if (b >= 0x80 && gCfg.macroman) {
            o += to_utf8(buf + o, b);
        } else {
            buf[o++] = b;
        }
    }
    if (o) sshd_send_data(buf, o);
}

void sshd_puts(const char *s)
{
    sshd_write(s, strlen(s));
    sshd_write("\n", 1);
}

static void end_channel(int status)
{
    while (c.in_kex && !c.dead) {       /* no channel messages mid-exchange */
        pump();
        if (c.in_kex) sshd_app_yield();
    }
    if (!c.chan || c.closed_out || c.dead) return;
    p_begin(MSG_CHANNEL_REQUEST);
    p_u32(c.rchan);
    p_cstr("exit-status");
    p_byte(0);
    p_u32((unsigned long)status);
    send_packet();
    p_begin(MSG_CHANNEL_EOF);
    p_u32(c.rchan);
    send_packet();
    p_begin(MSG_CHANNEL_CLOSE);
    p_u32(c.rchan);
    send_packet();
    c.closed_out = 1;
}

/* ---- the line editor for interactive sessions ---- */

static char gLine[1024];        /* the line being typed */
static int gLineOver;            /* it ran past the end */
static int gLineLen, gEsc, gHist, gLastCR;
static unsigned long gUni;
static int gUniLeft;

/* A new channel starts with an empty line: a session cut off mid-line
 * must not leave its half for the next one to run. */
static void line_reset(void)
{
    gLineLen = gLineOver = gEsc = gHist = gLastCR = gUniLeft = 0;
}

/* Typed text arrives as UTF-8; the shell works in MacRoman. Returns 0
 * while a character is still incomplete, else 1 with *pb the byte to
 * use. Every input path goes through here: the line editor, plain
 * stdin lines and the read command. */
static int utf8_in(unsigned *pb)
{
    unsigned b = *pb;
    if (gUniLeft) {
        if ((b & 0xc0) == 0x80) {
            gUni = gUni << 6 | (b & 63);
            if (--gUniLeft) return 0;
            *pb = gCfg.macroman ? (unsigned)from_unicode(gUni) : '?';
            return 1;
        }
        gUniLeft = 0;
    } else if (b >= 0xc0 && b < 0xf8 && gCfg.macroman) {
        gUniLeft = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : 1;
        gUni = b & (0x3f >> gUniLeft);
        return 0;
    }
    return 1;
}

static void prompt(void)
{
    gCapture = 1;
    sshd_write(sshd_app_prompt(), strlen(sshd_app_prompt()));
    gCapture = 0;
}

static void show_line(const char *s)
{
    while (gLineLen) {                  /* erase what is shown */
        sshd_write("\b \b", 3);
        gLineLen--;
    }
    strncpy(gLine, s, sizeof gLine - 1);
    gLine[sizeof gLine - 1] = 0;
    gLineLen = (int)strlen(gLine);
    sshd_write(gLine, gLineLen);
}

static int run_line(const char *line)
{
    int out;
    c.running = 1;
    c.interrupted = 0;
    gCapture = 1;
    out = sshd_app_run(line);
    gCapture = 0;
    c.running = 0;
    return out;
}

/* Feeds one typed byte; returns 1 when the user logs out. */
static int edit_byte(unsigned b)
{
    if (gEsc == 1) { gEsc = (b == '[' || b == 'O') ? 2 : 0; return 0; }
    if (gEsc == 2) {
        if ((b >= '0' && b <= '9') || b == ';') return 0;
        gEsc = 0;
        if (b == 'A' || b == 'B') {
            const char *h;
            gHist += b == 'A' ? 1 : -1;
            if (gHist < 0) gHist = 0;
            h = gHist ? sshd_app_history(gHist) : "";
            if (!h) { gHist--; h = sshd_app_history(gHist); if (!h) h = ""; }
            show_line(h);
        }
        return 0;
    }
    if (b == '\n' && gLastCR) { gLastCR = 0; return 0; }
    gLastCR = b == '\r';
    if (!utf8_in(&b)) return 0;
    switch (b) {
    case 0x1b:
        gEsc = 1;
        return 0;
    case '\r': case '\n': {
        int out;
        static char line[sizeof gLine];
        sshd_write("\n", 1);
        memcpy(line, gLine, gLineLen);
        line[gLineLen] = 0;
        gLineLen = 0;
        gHist = 0;
        out = run_line(line);
        if (!out) prompt();
        return out;
    }
    case 0x7f: case 0x08:
        if (gLineLen) { gLineLen--; sshd_write("\b \b", 3); }
        return 0;
    case 0x03:
        sshd_write("^C\n", 3);
        gLineLen = 0;
        prompt();
        return 0;
    case 0x04:
        return gLineLen == 0;
    case 0x15:
        show_line("");
        return 0;
    case 0x0c:
        sshd_write("\033[H\033[2J", 7);
        prompt();
        sshd_write(gLine, gLineLen);
        return 0;
    }
    if (b < 0x20) return 0;
    if (gLineLen < (int)sizeof gLine - 1) {
        char ch = (char)b;
        gLine[gLineLen++] = ch;
        sshd_write(&ch, 1);
    } else sshd_write("\a", 1);        /* full: ring, as a terminal does */
    return 0;
}

/* Without a pty: lines end in \n, nothing is echoed or prompted. */
static int plain_byte(unsigned b)
{
    if (!utf8_in(&b)) return 0;
    if (b == '\r') return 0;
    if (b == '\n') {
        gLine[gLineLen] = 0;
        gLineLen = 0;
        if (gLineOver) {               /* never run a cut line */
            static const char m[] = "macshell: line too long; not run\n";
            gLineOver = 0;
            sshd_write(m, sizeof m - 1);
            return 0;
        }
        return run_line(gLine);
    }
    if (gLineLen < (int)sizeof gLine - 1)
        gLine[gLineLen++] = (char)b;
    else gLineOver = 1;
    return 0;
}

int sshd_read_line(char *buf, int cap)
{
    int n = 0;
    while (!c.dead && c.chan) {
        while (inqlen && !c.dead) {
            unsigned b = inq[0];
            inq_take(1);
            if (!utf8_in(&b)) continue;
            if (b == '\r' || b == '\n') {
                if (c.pty) sshd_write("\n", 1);
                buf[n] = 0;
                return n;
            }
            if ((b == 0x7f || b == 8) && n) {
                n--;
                if (c.pty) sshd_write("\b \b", 3);
            } else if (b == 3) {
                c.interrupted = 1;
                buf[0] = 0;
                return -1;
            } else if (b >= 0x20 && n < cap - 1) {
                char ch = (char)b;
                buf[n++] = ch;
                if (c.pty) sshd_write(&ch, 1);
            }
        }
        if (c.eof_in) break;
        pump();
        sshd_app_yield();
    }
    buf[0] = 0;
    return -1;
}

/* ---- connection lifetime ---- */

static void conn_start(void)
{
    char peer[64];

    memset(&c, 0, sizeof c);
    rxlen = txlen = inqlen = 0;
    gLineLen = gEsc = gHist = gUniLeft = 0;
    c.up = 1;
    c.t0 = sshd_seconds();
    {
        unsigned char e[64];
        sshd_platform_entropy(e);
        sshd_rng_stir(e, sizeof e);
    }
    net_peer(peer, sizeof peer);
    logf_("connection from ", peer);
    {
        static const char crlf[] = "\r\n";
        memcpy(tx, VERSION, strlen(VERSION));
        memcpy(tx + strlen(VERSION), crlf, 2);
        txlen = (int)strlen(VERSION) + 2;
    }
    send_kexinit();
}

static void conn_end(void)
{
    int i;
    if (c.mode != MODE_NONE && c.started) {
#ifdef SSHD_SFTP
        if (c.mode == MODE_SFTP) sftp_end();
        else
#endif
        sshd_app_end();
    }
    for (i = 0; i < 50 && txlen && !net_send_idle(); i++) tx_flush();
    logf_("closing connection", NULL);
    net_close_client();
    logf_("connection closed", NULL);
    crypto_wipe(&c, sizeof c);
    c.up = 0;
}

int sshd_start(const SshdConfig *cfg)
{
    gCfg = *cfg;
    sshd_rng_stir(cfg->hostkey, 32);    /* secret and per machine */
    if (net_listen(cfg->port)) {
        logf_("cannot listen: ", net_error());
        return -1;
    }
    gListening = 1;
    {
        char m[40];
        snprintf(m, sizeof m, "listening on port %u", cfg->port);
        sshd_app_log(m);
    }
    return 0;
}

/* Ends the session politely: exit status, EOF, CLOSE. The client then
 * hangs up by itself, which reads better on its side than a reset. */
void sshd_end_session(void)
{
    if (c.up && !c.dead && !c.running && c.chan && !c.closed_out)
        end_channel(0);
}

void sshd_stop(void)
{
    if (c.up) {
        disconnect(11, "server stopping");
        conn_end();
    }
    if (gListening) net_shutdown();
    gListening = 0;
    crypto_wipe(&gCfg, sizeof gCfg);
}

static int gPolling;

void sshd_poll(void)
{
    if (!gListening) return;
    if (!c.up) {
        if (sshd_seconds() == gLastAccept || !net_accept()) return;
        gLastAccept = sshd_seconds();
        conn_start();
    }
    pump();
    /* Called again from inside: a command, or a send that waits for room
     * and yields. Only read the network then; feeding input from here
     * too mixed lines up and lost bytes. */
    if (c.running || gPolling) return;
    gPolling = 1;

    if (!c.dead && !c.authed && sshd_seconds() - c.t0 > GRACE)
        disconnect(2, "login took too long");

    if (!c.dead && c.chan && !c.closed_out) {
        if (c.mode == MODE_EXEC && c.exec_pending) {
            c.exec_pending = 0;
            c.started = 1;
            sshd_app_begin(0);
            if (c.cmd_len >= (int)sizeof c.cmd) {
                /* Cutting it could run another command: rm -r /a/b/c
                 * cut is rm -r /a. Refuse instead. */
                char m[96];
                snprintf(m, sizeof m, "macshell: command too long (%d bytes, at most %d); use a script\r\n",
                         c.cmd_len, (int)sizeof c.cmd - 1);
                sshd_write(m, strlen(m));
                end_channel(2);
            } else {
                run_line(c.cmd);
                end_channel(sshd_app_status());
            }
        } else if (c.mode == MODE_SHELL) {
            int out = 0;
            if (!c.started) {
                c.started = 1;
                gCapture = 1;
                sshd_app_begin(c.pty);
                gCapture = 0;
                if (c.pty) prompt();
            }
            while (inqlen && !out && !c.dead && c.chan) {
                unsigned b = inq[0];
                inq_take(1);
                out = c.pty ? edit_byte(b) : plain_byte(b);
            }
            if (out || (c.eof_in && !inqlen))
                end_channel(out ? 0 : sshd_app_status());
#ifdef SSHD_SFTP
        } else if (c.mode == MODE_SFTP) {
            int used;
            c.started = 1;
            c.running = 1;
            used = sftp_input(inq, inqlen);
            c.running = 0;
            if (used > 0) inq_take(used);
            if (c.eof_in && !inqlen) end_channel(0);
#endif
        }
    }
    gPolling = 0;
    if (c.dead) conn_end();
}
