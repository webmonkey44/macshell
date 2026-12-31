/*
 * sshnet.h -- the TCP the SSH server needs: listen on one port, take
 * one client at a time, move bytes without blocking.
 *
 *   sshnet_posix.c    BSD sockets (Unix builds, for testing)
 *   sshnet_mactcp.c   MacTCP driver calls (68k and PowerPC; Open
 *                     Transport provides the same calls)
 */
#ifndef SSHNET_H
#define SSHNET_H

int  net_listen(unsigned short port);           /* 0 = ok */
int  net_accept(void);                          /* 1 = a client is here */
int  net_recv(unsigned char *buf, int cap);     /* bytes; 0 = none yet; -1 = gone */
int  net_send(const unsigned char *buf, int n); /* bytes taken; -1 = gone */
int  net_send_idle(void);                       /* 1 = all sent */
void net_close_client(void);
void net_shutdown(void);
void net_peer(char *out, int cap);              /* "a.b.c.d:port" */
const char *net_error(void);

#endif
