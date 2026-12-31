/*
 * sshnet_posix.c -- sshnet.h on BSD sockets, for Unix test builds.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "sshnet.h"
#include "sshd.h"

static int gListen = -1, gClient = -1;
static char gErr[80], gPeer[64];

const char *net_error(void) { return gErr; }

int net_listen(unsigned short port)
{
    struct sockaddr_in a;
    int one = 1;

    gListen = socket(AF_INET, SOCK_STREAM, 0);
    if (gListen < 0) { snprintf(gErr, sizeof gErr, "%s", strerror(errno)); return -1; }
    setsockopt(gListen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(gListen, (struct sockaddr *)&a, sizeof a) || listen(gListen, 1)) {
        snprintf(gErr, sizeof gErr, "%s", strerror(errno));
        close(gListen);
        gListen = -1;
        return -1;
    }
    fcntl(gListen, F_SETFL, O_NONBLOCK);
    return 0;
}

int net_accept(void)
{
    struct sockaddr_in a;
    socklen_t al = sizeof a;

    if (gClient >= 0) return 1;
    gClient = accept(gListen, (struct sockaddr *)&a, &al);
    if (gClient < 0) {
        usleep(10000);                  /* the caller polls */
        return 0;
    }
    fcntl(gClient, F_SETFL, O_NONBLOCK);
    snprintf(gPeer, sizeof gPeer, "%s:%u", inet_ntoa(a.sin_addr), ntohs(a.sin_port));
    return 1;
}

int net_recv(unsigned char *buf, int cap)
{
    ssize_t n;
    if (gClient < 0) return -1;
    if (cap <= 0) return 0;
    n = recv(gClient, buf, cap, 0);
    if (n == 0) return -1;
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            usleep(1000);
            return 0;
        }
        return -1;
    }
    return (int)n;
}

int net_send(const unsigned char *buf, int n)
{
    ssize_t k;
    if (gClient < 0) return -1;
    k = send(gClient, buf, n, MSG_NOSIGNAL);
    if (k < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
        return -1;
    }
    return (int)k;
}

int net_send_idle(void) { return 1; }

void net_close_client(void)
{
    if (gClient >= 0) close(gClient);
    gClient = -1;
}

void net_shutdown(void)
{
    net_close_client();
    if (gListen >= 0) close(gListen);
    gListen = -1;
}

void net_peer(char *out, int cap) { snprintf(out, cap, "%s", gPeer); }

void sshd_platform_entropy(unsigned char out[64])
{
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(out, 1, 64, f) != 64) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        memcpy(out, &t, sizeof t);
    }
    if (f) fclose(f);
}

unsigned long sshd_seconds(void) { return (unsigned long)time(NULL); }
