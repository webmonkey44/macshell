/*
 * sshrng.c -- random numbers for the SSH server.
 *
 * A 32-byte ChaCha20 key, re-keyed from its own output after every
 * request (so old output cannot be recomputed). Seeded from the
 * platform's entropy and stirred with packet timings as they arrive.
 * Classic Mac OS has no entropy source; timers, the mouse and the
 * saved seed file are what there is.
 */
#include <string.h>
#include "sshd.h"
#include "sshcrypto.h"
#include "monocypher.h"

static unsigned char gKey[32];
static int gSeeded;

void sshd_rng_stir(const void *p, size_t n)
{
    sha256_ctx c;

    sha256_init(&c);
    sha256_update(&c, gKey, 32);
    sha256_update(&c, p, n);
    sha256_final(&c, gKey);
}

void sshd_random(void *out, size_t n)
{
    static const unsigned char nonce[8];
    unsigned char next[32];

    if (!gSeeded) {
        unsigned char e[64];
        sshd_platform_entropy(e);
        sshd_rng_stir(e, sizeof e);
        crypto_wipe(e, sizeof e);
        gSeeded = 1;
    }
    memset(out, 0, n);
    crypto_chacha20_djb(out, out, n, gKey, nonce, 1);
    memset(next, 0, 32);
    crypto_chacha20_djb(next, next, 32, gKey, nonce, 0);
    memcpy(gKey, next, 32);
    crypto_wipe(next, 32);
}
