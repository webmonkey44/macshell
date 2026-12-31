/*
 * sshd.h -- a small SSH-2 server for MacShell.
 *
 * One connection at a time, one session channel. Speaks what current
 * OpenSSH clients choose by default:
 *
 *   key exchange  mlkem768x25519-sha256, curve25519-sha256
 *   host key      ssh-ed25519
 *   cipher        chacha20-poly1305@openssh.com
 *   login         password, ssh-ed25519 public key
 *   channels      shell (with or without a pty), exec, sftp
 *
 * Memory is fixed: about 40 KB of buffers, no allocation per packet.
 * Everything runs from sshd_poll(), which the program calls from its
 * event loop; nothing blocks except while a command's output waits
 * for the client's window.
 */
#ifndef SSHD_H
#define SSHD_H

#include <stddef.h>

#define SSHD_MAX_KEYS 8

typedef struct {
    unsigned short port;
    const char    *password;        /* NULL or "" = no password login */
    int            nkeys;           /* authorized ssh-ed25519 keys */
    unsigned char  keys[SSHD_MAX_KEYS][32];
    unsigned char  hostkey[32];     /* ssh-ed25519 seed */
    int            macroman;        /* convert text MacRoman <-> UTF-8 */
} SshdConfig;

int  sshd_start(const SshdConfig *cfg);     /* 0 = listening */
void sshd_poll(void);
void sshd_stop(void);
void sshd_end_session(void);   /* close the channel; the client then leaves */
int  sshd_connected(void);                  /* a client is logged in */

/* While a remote command runs, the program's output functions send
 * their text here instead of to the screen. */
int  sshd_capturing(void);
void sshd_write(const char *s, size_t n);
void sshd_puts(const char *s);              /* sshd_write + newline */
int  sshd_read_line(char *buf, int cap);    /* for commands that ask */
int  sshd_should_stop(void);                /* ^C or the client gone, during a command */
int  sshd_interrupted(void);                /* ^C seen since the command began */

/* Host key in OpenSSH's public form ("ssh-ed25519 AAAA..."), for the
 * user to compare with what the client shows. */
void sshd_hostkey_line(const unsigned char seed[32], char *out, int cap);
/* Parses "ssh-ed25519 AAAA... comment"; 0 on success. */
int  sshd_parse_key(const char *line, unsigned char pub[32]);

/* ---- supplied by the program ---- */
int         sshd_app_run(const char *line);     /* nonzero = log out */
const char *sshd_app_prompt(void);
void        sshd_app_begin(int interactive);    /* session starts */
void        sshd_app_end(void);
const char *sshd_app_history(int offset);       /* NULL = none */
int         sshd_app_status(void);              /* last exit status */
void        sshd_app_log(const char *msg);
void        sshd_app_yield(void);               /* while output waits */

/* ---- random numbers (sshrng.c) ---- */
void sshd_rng_stir(const void *p, size_t n);
void sshd_random(void *out, size_t n);
void sshd_platform_entropy(unsigned char out[64]);   /* per platform */
unsigned long sshd_seconds(void);                    /* per platform */

#endif
