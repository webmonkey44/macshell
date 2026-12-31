/*
 * sshcrypto.c -- SHA-256, SHA-512, SHA-3, Ed25519 and ML-KEM-768
 * encapsulation for the SSH server. Plain portable C: no alignment or
 * byte order assumptions, so the same code runs on 68k and PowerPC.
 * Large working state is static, not on the stack: a classic Mac
 * application stack can be as small as 8 KB.
 */
#include <string.h>
#include "sshcrypto.h"
#include "monocypher.h"

/* ---- SHA-256 ---- */

static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(sha256_ctx *c, const uint8_t *p)
{
    uint32_t w[64], a, b, d, e, f, g, h, cc, t1, t2;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 |
               (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    for (; i < 64; i++) {
        uint32_t s0 = ROR32(w[i-15], 7) ^ ROR32(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR32(w[i-2], 17) ^ ROR32(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
    e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) +
             ((e & f) ^ (~e & g)) + K256[i] + w[i];
        t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) +
             ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

void sha256_init(sha256_ctx *c)
{
    static const uint32_t iv[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    memcpy(c->h, iv, sizeof iv);
    c->len_lo = c->len_hi = 0;
    c->fill = 0;
}

void sha256_update(sha256_ctx *c, const void *data, size_t n)
{
    const uint8_t *p = data;

    while (n--) {
        c->buf[c->fill++] = *p++;
        if ((c->len_lo += 8) < 8)
            c->len_hi++;
        if (c->fill == 64) {
            sha256_block(c, c->buf);
            c->fill = 0;
        }
    }
}

void sha256_final(sha256_ctx *c, uint8_t out[32])
{
    uint32_t lo = c->len_lo, hi = c->len_hi;
    uint8_t pad = 0x80;
    int i;

    sha256_update(c, &pad, 1);
    pad = 0;
    while (c->fill != 56)
        sha256_update(c, &pad, 1);
    for (i = 0; i < 4; i++)
        c->buf[56 + i] = (uint8_t)(hi >> (24 - 8 * i));
    for (i = 0; i < 4; i++)
        c->buf[60 + i] = (uint8_t)(lo >> (24 - 8 * i));
    sha256_block(c, c->buf);
    for (i = 0; i < 32; i++)
        out[i] = (uint8_t)(c->h[i / 4] >> (24 - 8 * (i % 4)));
    crypto_wipe(c, sizeof *c);
}

void sha256(uint8_t out[32], const void *p, size_t n)
{
    sha256_ctx c;
    sha256_init(&c);
    sha256_update(&c, p, n);
    sha256_final(&c, out);
}

void hmac_sha256(uint8_t out[32], const uint8_t key[32],
                 const uint8_t *a, size_t an, const uint8_t *b, size_t bn)
{
    uint8_t pad[64];
    sha256_ctx c;
    int i;

    for (i = 0; i < 64; i++) pad[i] = (uint8_t)((i < 32 ? key[i] : 0) ^ 0x36);
    sha256_init(&c);
    sha256_update(&c, pad, 64);
    sha256_update(&c, a, an);
    sha256_update(&c, b, bn);
    sha256_final(&c, out);
    for (i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5c;
    sha256_init(&c);
    sha256_update(&c, pad, 64);
    sha256_update(&c, out, 32);
    sha256_final(&c, out);
}

/* ---- AES (FIPS 197), byte oriented: small, no big tables ---- */

static const uint8_t SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static uint8_t xtime(uint8_t x) { return (uint8_t)(x << 1 ^ ((x >> 7) * 0x1b)); }

void aes_init(aes_ctx *c, const uint8_t *key, int bits)
{
    int nk = bits / 32, i, total;
    uint8_t rcon = 1, t[4];

    c->rounds = nk + 6;
    total = 16 * (c->rounds + 1);
    memcpy(c->rk, key, 4 * nk);
    for (i = 4 * nk; i < total; i += 4) {
        memcpy(t, c->rk + i - 4, 4);
        if (i / 4 % nk == 0) {
            uint8_t u = t[0];
            t[0] = SBOX[t[1]] ^ rcon; t[1] = SBOX[t[2]];
            t[2] = SBOX[t[3]];        t[3] = SBOX[u];
            rcon = xtime(rcon);
        } else if (nk > 6 && i / 4 % nk == 4) {
            t[0] = SBOX[t[0]]; t[1] = SBOX[t[1]];
            t[2] = SBOX[t[2]]; t[3] = SBOX[t[3]];
        }
        c->rk[i]   = c->rk[i - 4*nk]   ^ t[0];
        c->rk[i+1] = c->rk[i - 4*nk+1] ^ t[1];
        c->rk[i+2] = c->rk[i - 4*nk+2] ^ t[2];
        c->rk[i+3] = c->rk[i - 4*nk+3] ^ t[3];
    }
}

void aes_block(const aes_ctx *c, uint8_t out[16], const uint8_t in[16])
{
    uint8_t s[16], t[16];
    int r, i;

    for (i = 0; i < 16; i++) s[i] = in[i] ^ c->rk[i];
    for (r = 1; r <= c->rounds; r++) {
        for (i = 0; i < 16; i++)                /* SubBytes + ShiftRows */
            t[i] = SBOX[s[(i + 4 * (i % 4)) % 16]];
        if (r < c->rounds)
            for (i = 0; i < 16; i += 4) {       /* MixColumns */
                uint8_t a = t[i], b = t[i+1], cc = t[i+2], d = t[i+3], e = a ^ b ^ cc ^ d;
                s[i]   = a  ^ e ^ xtime(a ^ b);
                s[i+1] = b  ^ e ^ xtime(b ^ cc);
                s[i+2] = cc ^ e ^ xtime(cc ^ d);
                s[i+3] = d  ^ e ^ xtime(d ^ a);
            }
        else
            memcpy(s, t, 16);
        for (i = 0; i < 16; i++) s[i] ^= c->rk[16 * r + i];
    }
    memcpy(out, s, 16);
}

/* ---- SHA-512 ---- */

static const uint64_t K512[80] = {
    0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
    0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
    0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
    0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
};

#define ROR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

static uint64_t gW512[80];      /* static: 640 bytes off the stack */

static void sha512_block(sha512_ctx *c, const uint8_t *p)
{
    uint64_t *w = gW512, a, b, cc, d, e, f, g, h, t1, t2;
    int i, j;

    for (i = 0; i < 16; i++) {
        uint64_t v = 0;
        for (j = 0; j < 8; j++)
            v = v << 8 | p[8*i + j];
        w[i] = v;
    }
    for (; i < 80; i++) {
        uint64_t s0 = ROR64(w[i-15], 1) ^ ROR64(w[i-15], 8) ^ (w[i-15] >> 7);
        uint64_t s1 = ROR64(w[i-2], 19) ^ ROR64(w[i-2], 61) ^ (w[i-2] >> 6);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
    e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 80; i++) {
        t1 = h + (ROR64(e, 14) ^ ROR64(e, 18) ^ ROR64(e, 41)) +
             ((e & f) ^ (~e & g)) + K512[i] + w[i];
        t2 = (ROR64(a, 28) ^ ROR64(a, 34) ^ ROR64(a, 39)) +
             ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

void sha512_init(sha512_ctx *c)
{
    static const uint64_t iv[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL
    };
    memcpy(c->h, iv, sizeof iv);
    c->len_lo = c->len_hi = 0;
    c->fill = 0;
}

void sha512_update(sha512_ctx *c, const void *data, size_t n)
{
    const uint8_t *p = data;

    while (n--) {
        c->buf[c->fill++] = *p++;
        if ((c->len_lo += 8) < 8)
            c->len_hi++;
        if (c->fill == 128) {
            sha512_block(c, c->buf);
            c->fill = 0;
        }
    }
}

void sha512_final(sha512_ctx *c, uint8_t out[64])
{
    uint32_t lo = c->len_lo, hi = c->len_hi;
    uint8_t pad = 0x80;
    int i;

    sha512_update(c, &pad, 1);
    pad = 0;
    while (c->fill != 112)              /* 128-bit length; top 64 bits 0 */
        sha512_update(c, &pad, 1);
    memset(c->buf + 112, 0, 8);
    for (i = 0; i < 4; i++)
        c->buf[120 + i] = (uint8_t)(hi >> (24 - 8 * i));
    for (i = 0; i < 4; i++)
        c->buf[124 + i] = (uint8_t)(lo >> (24 - 8 * i));
    sha512_block(c, c->buf);
    for (i = 0; i < 64; i++)
        out[i] = (uint8_t)(c->h[i / 8] >> (56 - 8 * (i % 8)));
    crypto_wipe(c, sizeof *c);
}

/* ---- Ed25519 (RFC 8032) on Monocypher's EdDSA building blocks ---- */

static void ed25519_expand(uint8_t a[32], uint8_t prefix[32],
                           const uint8_t seed[32])
{
    sha512_ctx c;
    uint8_t h[64];

    sha512_init(&c);
    sha512_update(&c, seed, 32);
    sha512_final(&c, h);
    crypto_eddsa_trim_scalar(a, h);
    if (prefix)
        memcpy(prefix, h + 32, 32);
    crypto_wipe(h, sizeof h);
}

void ed25519_public(uint8_t pub[32], const uint8_t seed[32])
{
    uint8_t a[32];
    ed25519_expand(a, NULL, seed);
    crypto_eddsa_scalarbase(pub, a);
    crypto_wipe(a, sizeof a);
}

static void hash_ram(uint8_t out[32], const uint8_t R[32],
                     const uint8_t pub[32], const uint8_t *msg, size_t n)
{
    sha512_ctx c;
    uint8_t h[64];

    sha512_init(&c);
    sha512_update(&c, R, 32);
    sha512_update(&c, pub, 32);
    sha512_update(&c, msg, n);
    sha512_final(&c, h);
    crypto_eddsa_reduce(out, h);
}

void ed25519_sign(uint8_t sig[64], const uint8_t seed[32],
                  const uint8_t pub[32], const uint8_t *msg, size_t n)
{
    sha512_ctx c;
    uint8_t a[32], prefix[32], h[64], r[32], k[32];

    ed25519_expand(a, prefix, seed);
    sha512_init(&c);
    sha512_update(&c, prefix, 32);
    sha512_update(&c, msg, n);
    sha512_final(&c, h);
    crypto_eddsa_reduce(r, h);
    crypto_eddsa_scalarbase(sig, r);            /* R */
    hash_ram(k, sig, pub, msg, n);
    crypto_eddsa_mul_add(sig + 32, k, a, r);    /* S = k*a + r mod L */
    crypto_wipe(a, sizeof a);
    crypto_wipe(prefix, sizeof prefix);
    crypto_wipe(r, sizeof r);
}

int ed25519_verify(const uint8_t sig[64], const uint8_t pub[32],
                   const uint8_t *msg, size_t n)
{
    uint8_t k[32];
    hash_ram(k, sig, pub, msg, n);
    return crypto_eddsa_check_equation(sig, pub, k);
}

/* ---- SHA-3 (FIPS 202) ---- */

static const uint64_t KRC[24] = {
    0x0000000000000001ULL,0x0000000000008082ULL,0x800000000000808aULL,0x8000000080008000ULL,
    0x000000000000808bULL,0x0000000080000001ULL,0x8000000080008081ULL,0x8000000000008009ULL,
    0x000000000000008aULL,0x0000000000000088ULL,0x0000000080008009ULL,0x000000008000000aULL,
    0x000000008000808bULL,0x800000000000008bULL,0x8000000000008089ULL,0x8000000000008003ULL,
    0x8000000000008002ULL,0x8000000000000080ULL,0x000000000000800aULL,0x800000008000000aULL,
    0x8000000080008081ULL,0x8000000000008080ULL,0x0000000080000001ULL,0x8000000080008008ULL
};
static const uint8_t KROT[25] = {
    0, 1, 62, 28, 27, 36, 44, 6, 55, 20, 3, 10, 43, 25, 39, 41, 45, 15, 21, 8, 18, 2, 61, 56, 14
};

#define ROL64(x, n) ((n) ? ((x) << (n)) | ((x) >> (64 - (n))) : (x))

static void keccak_f(uint64_t s[25])
{
    uint64_t b[25], c[5], d;
    int r, x, y;

    for (r = 0; r < 24; r++) {
        for (x = 0; x < 5; x++)
            c[x] = s[x] ^ s[x+5] ^ s[x+10] ^ s[x+15] ^ s[x+20];
        for (x = 0; x < 5; x++) {
            d = c[(x+4) % 5] ^ ROL64(c[(x+1) % 5], 1);
            for (y = 0; y < 25; y += 5)
                s[y + x] ^= d;
        }
        for (x = 0; x < 5; x++)                 /* rho and pi */
            for (y = 0; y < 5; y++)
                b[y + 5 * ((2*x + 3*y) % 5)] = ROL64(s[x + 5*y], KROT[x + 5*y]);
        for (y = 0; y < 25; y += 5)             /* chi */
            for (x = 0; x < 5; x++)
                s[y + x] = b[y + x] ^ (~b[y + (x+1) % 5] & b[y + (x+2) % 5]);
        s[0] ^= KRC[r];
    }
}

typedef struct {
    uint64_t s[25];
    unsigned rate, pos;
} keccak;

static void kc_init(keccak *k, unsigned rate)
{
    memset(k, 0, sizeof *k);
    k->rate = rate;
}

static void kc_absorb(keccak *k, const uint8_t *p, size_t n)
{
    while (n--) {
        k->s[k->pos / 8] ^= (uint64_t)*p++ << (8 * (k->pos % 8));
        if (++k->pos == k->rate) {
            keccak_f(k->s);
            k->pos = 0;
        }
    }
}

static void kc_finish(keccak *k, uint8_t dsbyte)
{
    k->s[k->pos / 8] ^= (uint64_t)dsbyte << (8 * (k->pos % 8));
    k->s[(k->rate - 1) / 8] ^= (uint64_t)0x80 << (8 * ((k->rate - 1) % 8));
    keccak_f(k->s);
    k->pos = 0;
}

static void kc_squeeze(keccak *k, uint8_t *out, size_t n)
{
    while (n--) {
        if (k->pos == k->rate) {
            keccak_f(k->s);
            k->pos = 0;
        }
        *out++ = (uint8_t)(k->s[k->pos / 8] >> (8 * (k->pos % 8)));
        k->pos++;
    }
}

static keccak gK;               /* 200+ bytes: static, one user at a time */

static void sha3(uint8_t *out, unsigned outlen,
                 const uint8_t *a, size_t an, const uint8_t *b, size_t bn)
{
    kc_init(&gK, 200 - 2 * outlen);
    kc_absorb(&gK, a, an);
    kc_absorb(&gK, b, bn);
    kc_finish(&gK, 0x06);
    kc_squeeze(&gK, out, outlen);
}

/* ---- ML-KEM-768 encapsulation (FIPS 203) ---- */

#define Q 3329
#define KK 3

typedef int16_t poly[256];

static uint16_t gZeta[128];     /* 17^BitRev7(i) mod q */
static uint16_t gGamma[128];    /* 17^(2*BitRev7(i)+1) mod q */

static void ntt_tables(void)
{
    int i, j;
    uint32_t pw[256];

    if (gZeta[1])
        return;
    pw[0] = 1;
    for (i = 1; i < 256; i++)
        pw[i] = pw[i-1] * 17 % Q;
    for (i = 0; i < 128; i++) {
        int r = 0;
        for (j = 0; j < 7; j++)
            r |= ((i >> j) & 1) << (6 - j);
        gZeta[i] = (uint16_t)pw[r];
        gGamma[i] = (uint16_t)pw[2 * r + 1];
    }
}

static int16_t modq(int32_t x)
{
    x %= Q;
    return (int16_t)(x < 0 ? x + Q : x);
}

static void ntt(poly f)
{
    int len, start, j, i = 1;
    for (len = 128; len >= 2; len >>= 1)
        for (start = 0; start < 256; start += 2 * len) {
            int32_t z = gZeta[i++];
            for (j = start; j < start + len; j++) {
                int16_t t = modq(z * f[j + len]);
                f[j + len] = modq(f[j] - t);
                f[j] = modq(f[j] + t);
            }
        }
}

static void ntt_inv(poly f)
{
    int len, start, j, i = 127;
    for (len = 2; len <= 128; len <<= 1)
        for (start = 0; start < 256; start += 2 * len) {
            int32_t z = gZeta[i--];
            for (j = start; j < start + len; j++) {
                int16_t t = f[j];
                f[j] = modq(t + f[j + len]);
                f[j + len] = modq(z * (f[j + len] - t));
            }
        }
    for (j = 0; j < 256; j++)
        f[j] = modq((int32_t)f[j] * 3303);
}

/* acc += f * g in the NTT domain */
static void mul_acc(poly acc, const poly f, const poly g)
{
    int i;
    for (i = 0; i < 128; i++) {
        int32_t a0 = f[2*i], a1 = f[2*i+1], b0 = g[2*i], b1 = g[2*i+1];
        int32_t c0 = (a0 * b0 + modq(a1 * b1) * (int32_t)gGamma[i]) % Q;
        int32_t c1 = (a0 * b1 + a1 * b0) % Q;
        acc[2*i] = modq(acc[2*i] + c0);
        acc[2*i+1] = modq(acc[2*i+1] + c1);
    }
}

/* Algorithm 7: rejection sampling from SHAKE128(rho || j || i). */
static void sample_ntt(poly a, const uint8_t rho[32], uint8_t j, uint8_t i)
{
    uint8_t b[3], ji[2];
    int n = 0;

    ji[0] = j;
    ji[1] = i;
    kc_init(&gK, 168);
    kc_absorb(&gK, rho, 32);
    kc_absorb(&gK, ji, 2);
    kc_finish(&gK, 0x1f);
    while (n < 256) {
        int d1, d2;
        kc_squeeze(&gK, b, 3);
        d1 = b[0] | (b[1] & 15) << 8;
        d2 = b[1] >> 4 | b[2] << 4;
        if (d1 < Q)
            a[n++] = (int16_t)d1;
        if (d2 < Q && n < 256)
            a[n++] = (int16_t)d2;
    }
}

/* Algorithm 8 with eta = 2, from PRF = SHAKE256(r || n, 128). */
static void sample_cbd(poly f, const uint8_t r[32], uint8_t n)
{
    uint8_t b[128];
    int i;

    kc_init(&gK, 136);
    kc_absorb(&gK, r, 32);
    kc_absorb(&gK, &n, 1);
    kc_finish(&gK, 0x1f);
    kc_squeeze(&gK, b, sizeof b);
    for (i = 0; i < 256; i++) {
        int bits = b[i / 2] >> (4 * (i & 1));
        int x = (bits & 1) + (bits >> 1 & 1);
        int y = (bits >> 2 & 1) + (bits >> 3 & 1);
        f[i] = modq(x - y);
    }
}

static void encode_bits(uint8_t *out, const poly f, int d)
{
    uint32_t acc = 0;
    int bits = 0, i;

    for (i = 0; i < 256; i++) {
        acc |= (uint32_t)f[i] << bits;
        bits += d;
        while (bits >= 8) {
            *out++ = (uint8_t)acc;
            acc >>= 8;
            bits -= 8;
        }
    }
}

static void compress(poly f, int d)
{
    int i;
    for (i = 0; i < 256; i++)
        f[i] = (int16_t)((((uint32_t)f[i] << d) + Q / 2) / Q & ((1u << d) - 1));
}

static poly gT[KK], gY[KK], gU[KK], gA, gV, gE;

int mlkem768_encaps(uint8_t ct[MLKEM768_CT_BYTES], uint8_t key[32],
                    const uint8_t ek[MLKEM768_EK_BYTES],
                    const uint8_t random[32])
{
    const uint8_t *rho = ek + 384 * KK;
    uint8_t h[32], kr[64];
    int i, j;

    ntt_tables();
    /* t-hat, with the modulus check of section 7.2 */
    for (i = 0; i < KK; i++)
        for (j = 0; j < 128; j++) {
            const uint8_t *p = ek + 384 * i + 3 * j;
            int a = p[0] | (p[1] & 15) << 8, b = p[1] >> 4 | p[2] << 4;
            if (a >= Q || b >= Q)
                return -1;
            gT[i][2*j] = (int16_t)a;
            gT[i][2*j+1] = (int16_t)b;
        }

    sha3(h, 32, ek, MLKEM768_EK_BYTES, NULL, 0);      /* H(ek) */
    sha3(kr, 64, random, 32, h, 32);                  /* G(m || H(ek)) */

    /* K-PKE.Encrypt(ek, m, r), r = kr[32..63] */
    for (i = 0; i < KK; i++) {
        sample_cbd(gY[i], kr + 32, (uint8_t)i);
        ntt(gY[i]);
    }
    for (i = 0; i < KK; i++) {                  /* u = NTT^-1(A^T y) + e1 */
        memset(gU[i], 0, sizeof(poly));
        for (j = 0; j < KK; j++) {
            sample_ntt(gA, rho, (uint8_t)i, (uint8_t)j);  /* A[j][i] */
            mul_acc(gU[i], gA, gY[j]);
        }
        ntt_inv(gU[i]);
        sample_cbd(gE, kr + 32, (uint8_t)(KK + i));
        for (j = 0; j < 256; j++)
            gU[i][j] = modq(gU[i][j] + gE[j]);
    }
    memset(gV, 0, sizeof gV);                   /* v = NTT^-1(t^T y) + e2 + mu */
    for (j = 0; j < KK; j++)
        mul_acc(gV, gT[j], gY[j]);
    ntt_inv(gV);
    sample_cbd(gE, kr + 32, 2 * KK);
    for (j = 0; j < 256; j++) {
        int bit = random[j / 8] >> (j % 8) & 1;
        gV[j] = modq(gV[j] + gE[j] + (bit ? (Q + 1) / 2 : 0));
    }
    for (i = 0; i < KK; i++) {
        compress(gU[i], 10);
        encode_bits(ct + 320 * i, gU[i], 10);
    }
    compress(gV, 4);
    encode_bits(ct + 320 * KK, gV, 4);
    memcpy(key, kr, 32);
    crypto_wipe(kr, sizeof kr);
    crypto_wipe(gY, sizeof gY);
    crypto_wipe(gE, sizeof gE);
    return 0;
}
