/* crypto_test.c -- prints hashes, Ed25519 and ML-KEM results for
 * test/crypto_test.sh to compare against Python and OpenSSL. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sshcrypto.h"

static void hex(const unsigned char *p, size_t n)
{
    while (n--) printf("%02x", *p++);
    printf("\n");
}

static unsigned char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    static unsigned char buf[1 << 20];
    if (!f) { perror(path); exit(1); }
    *n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return buf;
}

int main(int argc, char **argv)
{
    size_t n;
    unsigned char *p, out[64];

    if (argc == 3 && !strcmp(argv[1], "sha256")) {
        p = slurp(argv[2], &n); sha256(out, p, n); hex(out, 32);
    } else if (argc == 3 && !strcmp(argv[1], "sha512")) {
        sha512_ctx c; p = slurp(argv[2], &n);
        sha512_init(&c); sha512_update(&c, p, n); sha512_final(&c, out); hex(out, 64);
    } else if (argc == 4 && !strcmp(argv[1], "sign")) {     /* seed msg */
        unsigned char seed[32], pub[32], sig[64];
        memcpy(seed, slurp(argv[2], &n), 32);
        ed25519_public(pub, seed);
        p = slurp(argv[3], &n);
        ed25519_sign(sig, seed, pub, p, n);
        hex(pub, 32); hex(sig, 64);
        printf("verify %d\n", ed25519_verify(sig, pub, p, n));
        sig[5] ^= 1;
        printf("verify-bad %d\n", ed25519_verify(sig, pub, p, n));
    } else if (argc == 5 && !strcmp(argv[1], "encaps")) {   /* ek ct-out key-out */
        static unsigned char ct[MLKEM768_CT_BYTES];
        unsigned char key[32], m[32];
        FILE *f;
        int i;
        for (i = 0; i < 32; i++) m[i] = (unsigned char)rand();
        p = slurp(argv[2], &n);
        if (n != MLKEM768_EK_BYTES) { fprintf(stderr, "ek %zu\n", n); return 1; }
        if (mlkem768_encaps(ct, key, p, m)) { fprintf(stderr, "bad ek\n"); return 1; }
        f = fopen(argv[3], "wb"); fwrite(ct, 1, sizeof ct, f); fclose(f);
        f = fopen(argv[4], "wb"); fwrite(key, 1, 32, f); fclose(f);
    } else if (argc == 4 && !strcmp(argv[1], "aesctr")) {  /* keyfile(32 key + 16 iv) bits < data */
        aes_ctx a; unsigned char k[48], ctr[16], ks[16]; int bits = atoi(argv[3]), i, j;
        static unsigned char d[1 << 20];
        memcpy(k, slurp(argv[2], &n), 48);
        aes_init(&a, k, bits);
        memcpy(ctr, k + 32, 16);
        n = fread(d, 1, sizeof d, stdin);
        for (i = 0; i < (int)n; i += 16) {
            aes_block(&a, ks, ctr);
            for (j = 0; j < 16 && i + j < (int)n; j++) d[i + j] ^= ks[j];
            for (j = 15; j >= 0 && ++ctr[j] == 0; j--) ;
        }
        fwrite(d, 1, n, stdout);
    } else if (argc == 4 && !strcmp(argv[1], "hmac")) {    /* keyfile(32) msgfile */
        unsigned char k[32];
        memcpy(k, slurp(argv[2], &n), 32);
        p = slurp(argv[3], &n);
        hmac_sha256(out, k, p, n, NULL, 0); hex(out, 32);
    } else {
        fprintf(stderr, "usage\n"); return 2;
    }
    return 0;
}
