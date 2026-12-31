/*
 * sshcrypto.h -- the hashes and key exchange the SSH server needs on
 * top of Monocypher: SHA-256, SHA-512, SHA-3/SHAKE, Ed25519 (with
 * SHA-512, as SSH uses it) and ML-KEM-768 encapsulation.
 */
#ifndef SSHCRYPTO_H
#define SSHCRYPTO_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint8_t  buf[64];
    uint32_t len_lo, len_hi;
    unsigned fill;
} sha256_ctx;

void sha256_init(sha256_ctx *c);
void sha256_update(sha256_ctx *c, const void *p, size_t n);
void sha256_final(sha256_ctx *c, uint8_t out[32]);
void sha256(uint8_t out[32], const void *p, size_t n);

typedef struct {
    uint64_t h[8];
    uint8_t  buf[128];
    uint32_t len_lo, len_hi;
    unsigned fill;
} sha512_ctx;

void sha512_init(sha512_ctx *c);
void sha512_update(sha512_ctx *c, const void *p, size_t n);
void sha512_final(sha512_ctx *c, uint8_t out[64]);

void hmac_sha256(uint8_t out[32], const uint8_t key[32],
                 const uint8_t *a, size_t an, const uint8_t *b, size_t bn);

/* AES-128/256, encryption only (CTR mode needs no more). */
typedef struct {
    uint8_t rk[240];
    int     rounds;
} aes_ctx;

void aes_init(aes_ctx *c, const uint8_t *key, int bits);
void aes_block(const aes_ctx *c, uint8_t out[16], const uint8_t in[16]);

/* Ed25519 as in RFC 8032. The secret is the 32-byte seed. */
void ed25519_public(uint8_t pub[32], const uint8_t seed[32]);
void ed25519_sign(uint8_t sig[64], const uint8_t seed[32],
                  const uint8_t pub[32], const uint8_t *msg, size_t n);
int  ed25519_verify(const uint8_t sig[64], const uint8_t pub[32],
                    const uint8_t *msg, size_t n);       /* 0 = good */

/* ML-KEM-768 (FIPS 203), the encapsulating side only: the server gets
 * the client's encapsulation key and answers with a ciphertext. */
#define MLKEM768_EK_BYTES 1184
#define MLKEM768_CT_BYTES 1088
int mlkem768_encaps(uint8_t ct[MLKEM768_CT_BYTES], uint8_t key[32],
                    const uint8_t ek[MLKEM768_EK_BYTES],
                    const uint8_t random[32]);           /* 0 = good */

#endif
