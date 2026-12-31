/*
 * sshnet_mactcp.c -- sshnet.h on the MacTCP driver (.IPP).
 *
 * MacTCP is on System 7 Macs (68k and PowerPC); Open Transport, from
 * System 7.5.3 / Mac OS 8 on, answers the same calls. One TCP stream:
 * a passive open waits for a client, the client is served, the stream
 * is closed and the passive open starts again.
 *
 * Calls that could wait (open, send) are asynchronous and polled
 * through ioResult; receives ask TCPStatus first and then read only
 * what is there, so nothing ever blocks the event loop.
 */
#include <MacTypes.h>
#include <Devices.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Events.h>
#include <Timer.h>
#include <MacTCP.h>
#include <stdio.h>
#include <string.h>
#include "sshnet.h"
#include "sshd.h"

#define RCVBUF  16384           /* MacTCP's own buffer for the stream */
#define SENDCAP 4096

static short gRef;
static StreamPtr gStream;
static Ptr gRcvBuf;
static TCPiopb gOpen, gSend;
static unsigned short gPort;
static int gConnected, gSending;
static unsigned char gSendBuf[SENDCAP];
static wdsEntry gWds[2];
static char gErr[64], gPeer[32];

const char *net_error(void) { return gErr; }

static OSErr control(TCPiopb *pb, short code, int async)
{
    pb->ioCRefNum = gRef;
    pb->csCode = code;
    pb->tcpStream = gStream;
    pb->ioCompletion = NULL;
    return async ? PBControlAsync((ParmBlkPtr)pb) : PBControlSync((ParmBlkPtr)pb);
}

static int new_stream(void);
static int wait_done(TCPiopb *pb, int ticks);

static void listen_again(void)
{
    memset(&gOpen, 0, sizeof gOpen);
    gOpen.csParam.open.localPort = gPort;
    gConnected = 0;
    control(&gOpen, TCPPassiveOpen, 1);
}

/* The receive buffer is kept and reused: after a TCPRelease MacTCP
 * gives it back. */
static int make_stream(void)
{
    TCPiopb pb;
    OSErr e;

    memset(&pb, 0, sizeof pb);
    pb.csParam.create.rcvBuff = gRcvBuf;
    pb.csParam.create.rcvBuffLen = RCVBUF;
    gStream = 0;
    e = control(&pb, TCPCreate, 0);
    if (e) {
        snprintf(gErr, sizeof gErr, "cannot make a TCP stream (%d)", e);
        return -1;
    }
    gStream = pb.tcpStream;
    return 0;
}

int net_listen(unsigned short port)
{
    OSErr e;

    e = OpenDriver("\p.IPP", &gRef);
    if (e) { snprintf(gErr, sizeof gErr, "MacTCP is not installed (%d)", e); return -1; }
    gRcvBuf = NewPtr(RCVBUF);
    if (!gRcvBuf) { snprintf(gErr, sizeof gErr, "out of memory"); return -1; }
    if (make_stream()) {
        DisposePtr(gRcvBuf);
        gRcvBuf = NULL;
        return -1;
    }
    gPort = port;
    listen_again();
    return 0;
}

int net_accept(void)
{
    static unsigned long nextCheck;

    if (gConnected) return 1;
    if (!gStream) return 0;
    if (gOpen.ioResult > 0) {                          /* still waiting */
        /* Every 30 s make sure the stream really is listening (state 2).
         * A refused port with the open still pending was seen once. */
        if (TickCount() >= nextCheck) {
            TCPiopb pb;
            nextCheck = TickCount() + 30 * 60;
            memset(&pb, 0, sizeof pb);
            if (control(&pb, TCPStatus, 0) == noErr &&
                pb.csParam.status.connectionState == 2)
                return 0;
            {
                char m[48];
                snprintf(m, sizeof m, "network: not listening (state %d), new stream",
                         (int)pb.csParam.status.connectionState);
                sshd_app_log(m);
            }
            new_stream();
            wait_done(&gOpen, 60);
            listen_again();
        }
        return 0;
    }
    if (gOpen.ioResult != noErr) {
        /* Log it, and start over with a fresh stream: a passive open
         * that fails at once would otherwise be retried forever while
         * clients get "connection refused". */
        char m[48];
        snprintf(m, sizeof m, "network: listen failed (%d), new stream",
                 (int)gOpen.ioResult);
        sshd_app_log(m);
        new_stream();
        listen_again();
        return 0;
    }
    {
        unsigned long a = gOpen.csParam.open.remoteHost;
        snprintf(gPeer, sizeof gPeer, "%lu.%lu.%lu.%lu:%u",
                 a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255,
                 (unsigned)gOpen.csParam.open.remotePort);
    }
    gConnected = 1;
    return 1;
}

int net_recv(unsigned char *buf, int cap)
{
    TCPiopb pb;
    unsigned short avail;

    if (!gConnected) return -1;
    memset(&pb, 0, sizeof pb);
    if (control(&pb, TCPStatus, 0)) return -1;        /* the connection is gone */
    avail = pb.csParam.status.amtUnreadData;
    if (!avail) {
        /* established is 8; past it the client has closed its side */
        return pb.csParam.status.connectionState > 8 ? -1 : 0;
    }
    if (cap > (int)avail) cap = avail;
    if (cap <= 0) return 0;
    memset(&pb, 0, sizeof pb);
    pb.csParam.receive.commandTimeoutValue = 1;
    pb.csParam.receive.rcvBuff = (Ptr)buf;
    pb.csParam.receive.rcvBuffLen = (unsigned short)cap;
    if (control(&pb, TCPRcv, 0)) return -1;
    return pb.csParam.receive.rcvBuffLen;
}

int net_send(const unsigned char *buf, int n)
{
    if (!gConnected) return -1;
    if (gSending) {
        if (gSend.ioResult > 0) return 0;              /* the last one is still going */
        gSending = 0;
        if (gSend.ioResult != noErr) return -1;
    }
    if (n > SENDCAP) n = SENDCAP;
    memcpy(gSendBuf, buf, n);
    gWds[0].length = (unsigned short)n;
    gWds[0].ptr = (Ptr)gSendBuf;
    gWds[1].length = 0;
    gWds[1].ptr = NULL;
    memset(&gSend, 0, sizeof gSend);
    gSend.csParam.send.pushFlag = 1;
    gSend.csParam.send.wdsPtr = (Ptr)gWds;
    if (control(&gSend, TCPSend, 1)) return -1;
    gSending = 1;
    return n;
}

int net_send_idle(void)
{
    return !gSending || gSend.ioResult <= 0;
}

/* Wait (with a deadline) for an async call to finish. */
static int wait_done(TCPiopb *pb, int ticks)
{
    unsigned long t = TickCount() + ticks;
    while (pb->ioResult > 0 && TickCount() < t) SystemTask();
    return pb->ioResult <= 0;
}

static int make_stream(void);

/* Drop the stream (TCPRelease ends every call still queued on it) and
 * make a new one. */
static int new_stream(void)
{
    TCPiopb pb;

    if (gStream) {
        memset(&pb, 0, sizeof pb);
        control(&pb, TCPRelease, 0);
        wait_done(&gSend, 60);
    }
    gStream = 0;
    gSending = 0;
    gConnected = 0;
    return make_stream();
}

/*
 * Nothing here may block. A sync TCPClose on a broken connection, or
 * reusing gSend while the driver still holds it, hung the whole Mac.
 * So: a graceful close with a 5 s cap, then abort, then make sure no
 * call of ours is still queued. If one is, the stream is wedged: drop
 * it and make a new one.
 */
void net_close_client(void)
{
    static TCPiopb cl;
    TCPiopb pb;

    if (!gConnected) return;
    if (gSending) wait_done(&gSend, 120);
    memset(&cl, 0, sizeof cl);
    cl.csParam.close.validityFlags = 0xC0;             /* timeout value and action */
    cl.csParam.close.ulpTimeoutValue = 5;
    cl.csParam.close.ulpTimeoutAction = 1;             /* abort */
    if (control(&cl, TCPClose, 1) == noErr) wait_done(&cl, 5 * 60 + 30);
    memset(&pb, 0, sizeof pb);
    control(&pb, TCPAbort, 0);
    if ((gSending && !wait_done(&gSend, 120)) || !wait_done(&cl, 120)) {
        sshd_app_log("network: stream stuck, making a new one");
        if (new_stream()) return;                      /* net_accept stays 0 */
    }
    gSending = 0;
    listen_again();
}

void net_shutdown(void)
{
    TCPiopb pb;
    if (!gStream) return;
    sshd_app_log("network: shutting down");
    memset(&pb, 0, sizeof pb);
    control(&pb, TCPAbort, 0);
    memset(&pb, 0, sizeof pb);
    control(&pb, TCPRelease, 0);
    gStream = 0;
    gConnected = 0;
    if (gRcvBuf) DisposePtr(gRcvBuf);
    gRcvBuf = NULL;
}

void net_peer(char *out, int cap) { snprintf(out, cap, "%s", gPeer); }

/* What a Mac has: clocks, the mouse, the state of memory. The secret
 * host key is stirred in as well (sshd_start), so two Macs started
 * the same way still differ. */
void sshd_platform_entropy(unsigned char out[64])
{
    UnsignedWide us;
    unsigned long v[16];
    int i;

    Microseconds(&us);
    v[0] = us.lo;
    v[1] = us.hi;
    v[2] = TickCount();
    GetDateTime(&v[3]);
    v[4] = (unsigned long)FreeMem();
    v[5] = (unsigned long)MaxBlock();
    v[6] = *(unsigned long *)0x0830;                   /* low memory: the mouse */
    v[7] = (unsigned long)&us;
    for (i = 8; i < 16; i++) {
        Microseconds(&us);
        v[i] = us.lo ^ (v[i - 1] << 5);
    }
    memcpy(out, v, 64);
}

unsigned long sshd_seconds(void)
{
    unsigned long t;
    GetDateTime(&t);
    return t;
}
