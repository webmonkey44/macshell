/*
 * sftp.h -- SFTP version 3 over the SSH session channel, on the
 * shell's filesystem layer (shellfs.h), so paths are the shell's.
 */
#ifndef SFTP_H
#define SFTP_H

void sftp_begin(void);
int  sftp_input(const unsigned char *p, int n);   /* bytes used */
void sftp_end(void);

void sshd_send_data(const void *data, int n);     /* in sshd.c */

#endif
