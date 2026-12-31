/*
 * shproc_mac.c -- see shproc.h. The Process Manager half.
 */

#include <MacTypes.h>
#include <Processes.h>
#include <AppleEvents.h>
#include <Files.h>
#include <Resources.h>
#include <MacMemory.h>   /* BlockMove */

#include <string.h>
#include <stdio.h>

#include "shproc.h"
#include "procfs.h"
#include "mactrap.h"   /* mac_has_procmgr: none on System 6 */

/* Finds the REAL Process Serial Number for a pid, rather than rebuilding
 * one from it.
 *
 * The pid is only the PSN's low word. Reconstructing the other half as
 * zero would be an assumption, and the operations that use a PSN are the
 * ones that ACT -- quitting a process, bringing it to the front. A
 * wrong PSN there does not fail quietly, it addresses the wrong
 * program. So the list is walked and the PSN the Process Manager
 * actually handed back is used, both words of it.
 *
 * One enumeration, over a handful of processes. */
static int psn_for_pid(long pid, ProcessSerialNumber *out) {
    ProcessSerialNumber psn;
    if (!mac_has_procmgr()) return 0;
    psn.highLongOfPSN = 0;
    psn.lowLongOfPSN  = kNoProcess;
    while (GetNextProcess(&psn) == noErr) {
        if ((long)psn.lowLongOfPSN == pid) { *out = psn; return 1; }
    }
    return 0;
}

static void pstr_to_c(const unsigned char *p, char *out, int cap) {
    int n = p[0], i;
    if (n > cap - 1) n = cap - 1;
    for (i = 0; i < n; i++) out[i] = (char)p[i + 1];
    out[n] = '\0';
}

int shproc_next(ShProcIter *iter, ShProcInfo *out) {
    ProcessSerialNumber psn, self;
    ProcessInfoRec      info;
    Str31               name;
    FSSpec              spec;

    if (!iter || !out || !mac_has_procmgr()) return 0;

    if (!iter->started) {
        psn.highLongOfPSN = 0;
        psn.lowLongOfPSN  = kNoProcess;
    } else {
        /* Both words, exactly as the Process Manager last gave them. */
        psn.highLongOfPSN = iter->hi;
        psn.lowLongOfPSN  = iter->lo;
    }

    if (GetNextProcess(&psn) != noErr) return 0;

    memset(&info, 0, sizeof(info));
    info.processInfoLength = sizeof(info);
    info.processName       = (StringPtr)name;
    info.processAppSpec    = &spec;
    if (GetProcessInformation(&psn, &info) != noErr) return 0;

    memset(out, 0, sizeof(*out));
    out->pid      = (long)psn.lowLongOfPSN;
    out->launcher = (long)info.processLauncher.lowLongOfPSN;
    pstr_to_c((const unsigned char *)name, out->name, sizeof(out->name));

    out->creator[0] = (char)((info.processSignature >> 24) & 0xFF);
    out->creator[1] = (char)((info.processSignature >> 16) & 0xFF);
    out->creator[2] = (char)((info.processSignature >> 8) & 0xFF);
    out->creator[3] = (char)(info.processSignature & 0xFF);
    out->creator[4] = '\0';

    /* Reported in KB. A partition is quoted in KB everywhere on this
     * system -- the Finder's Get Info, the SIZE resource -- so bytes
     * would be the odd one out. */
    out->sizeK = (long)(info.processSize / 1024);
    out->freeK = (long)(info.processFreeMem / 1024);
    out->base  = (unsigned long)info.processLocation;

    /* modeOnlyBackground marks a process with no user interface: a
     * driver or a server, not something with a window. Worth flagging
     * because it explains why a name in the list has nothing on
     * screen. */
    out->isBackground = (info.processMode & modeOnlyBackground) ? 1 : 0;

    if (GetCurrentProcess(&self) == noErr)
        out->isSelf = (self.lowLongOfPSN == psn.lowLongOfPSN &&
                       self.highLongOfPSN == psn.highLongOfPSN);
    /* For ourselves, processFreeMem has the same blind spot as
     * FreeMem(): heap room not yet expanded into is not counted. */
    if (out->isSelf) out->freeK = procfs_app_free_kb();

    iter->hi      = psn.highLongOfPSN;
    iter->lo      = psn.lowLongOfPSN;
    iter->started = 1;
    return 1;
}

int shproc_quit(long pid, char *err, int errCap) {
    ProcessSerialNumber psn, self;
    AppleEvent          ae, reply;
    AEDesc              target;
    OSErr               e;
    const char         *why = 0;

    if (!mac_has_procmgr()) { why = "needs System 7"; goto fail; }
    if (!psn_for_pid(pid, &psn)) { why = "no such process"; goto fail; }

    /* Refused rather than attempted. Asking ourselves to quit through
     * the Apple Event Manager would be a strange way to leave, and the
     * shell has `exit` -- which also gets the chance to tidy up. */
    if (GetCurrentProcess(&self) == noErr &&
        self.lowLongOfPSN == psn.lowLongOfPSN &&
        self.highLongOfPSN == psn.highLongOfPSN) {
        why = "that is this shell -- use `exit`";
        goto fail;
    }

    e = AECreateDesc(typeProcessSerialNumber, (Ptr)&psn, sizeof(psn), &target);
    if (e != noErr) { why = "could not address that process"; goto fail; }

    e = AECreateAppleEvent(kCoreEventClass, kAEQuitApplication, &target,
                           kAutoGenerateReturnID, kAnyTransactionID, &ae);
    AEDisposeDesc(&target);
    if (e != noErr) { why = "could not build the quit request"; goto fail; }

    /* kAENoReply: a quit may put up a "save changes?" dialog and sit
     * there for as long as the user likes, and waiting for a reply
     * would hang this shell behind it. */
    e = AESend(&ae, &reply, kAENoReply, kAENormalPriority,
               kAEDefaultTimeout, 0L, 0L);
    AEDisposeDesc(&ae);

    if (e == noErr) return 0;
    if (e == procNotFound) why = "no such process";
    else {
        /* Keep the error number: "would not accept" covers several
         * different failures (-903 the sender is not aware, -1712
         * timeout, -609 connection gone). */
        static char buf[64];
        snprintf(buf, sizeof buf, "quit request failed (error %d)", (int)e);
        why = buf;
    }

fail:
    if (err && errCap > 0) {
        int n = 0;
        while (why[n] && n < errCap - 1) { err[n] = why[n]; n++; }
        err[n] = '\0';
    }
    return 1;
}

/* ---- what kind of code is it running ------------------------------- */

/* 68k code lives in 'CODE' resources; a PowerPC application carries a
 * 'cfrg' fragment descriptor instead; a fat binary has both, which is
 * how it manages to run on either machine. Counting them is therefore
 * the whole test.
 *
 * Count1Resources, not CountResources: the latter searches the entire
 * resource chain, which includes the System file and this application,
 * and would report a 'CODE' resource belonging to somebody else.
 *
 * CurResFile is saved and restored around the whole thing. Opening a
 * resource file makes it current as a side effect, and leaving it that
 * way would send every later GetResource call in the shell to the wrong
 * file -- a bug that would surface far from here. */
int shproc_arch(long pid, char *out, int cap) {
    ProcessSerialNumber psn;
    ProcessInfoRec      info;
    Str31               name;
    FSSpec              spec;
    short               saved, ref;
    int                 ppc = 0, m68k = 0;
    const char         *answer;

    if (!out || cap < 8) return 1;
    strcpy(out, "?");

    if (!psn_for_pid(pid, &psn)) return 1;
    memset(&info, 0, sizeof(info));
    info.processInfoLength = sizeof(info);
    info.processName       = (StringPtr)name;
    info.processAppSpec    = &spec;
    if (GetProcessInformation(&psn, &info) != noErr) return 1;

    saved = CurResFile();
    /* Read-only: the application is running and its own fork is already
     * open, and asking for write access would be refused. */
    ref = FSpOpenResFile(&spec, fsRdPerm);
    if (ref == -1) { UseResFile(saved); return 1; }

    UseResFile(ref);
    ppc  = Count1Resources('cfrg') > 0;
    m68k = Count1Resources('CODE') > 0;
    CloseResFile(ref);
    UseResFile(saved);

    if (ppc && m68k)   answer = "68k+PPC";
    else if (ppc)      answer = "PPC";
    else if (m68k)     answer = "68k";
    else               return 1;               /* neither: leave "?" */

    strncpy(out, answer, (size_t)cap - 1);
    out[cap - 1] = '\0';
    return 0;
}

/* ---- reading a process's memory ------------------------------------ */

int shproc_read(long pid, unsigned long offset, void *buf, int len,
                char *err, int errCap) {
    ShProcInfo p;
    ShProcIter it = SHPROC_ITER_INIT;
    int found = 0;
    const char *why = 0;
    unsigned long size;

    if (!buf || len <= 0) { why = "nothing to read"; goto fail; }

    while (shproc_next(&it, &p)) if (p.pid == pid) { found = 1; break; }
    if (!found) { why = "no such process"; goto fail; }

    if (p.base == 0) { why = "that process reports no partition"; goto fail; }

    size = (unsigned long)p.sizeK * 1024UL;
    if (offset >= size) { why = "past the end of its partition"; goto fail; }
    /* Trimmed rather than refused: asking for more than is left is a
     * reasonable thing to do at the end of a dump. */
    if (offset + (unsigned long)len > size)
        len = (int)(size - offset);

    /* The copy itself. One flat address space with no protection is
     * what makes this possible at all -- and what made the check above
     * mandatory. */
    BlockMove((Ptr)(p.base + offset), (Ptr)buf, (Size)len);
    return len;

fail:
    if (err && errCap > 0) {
        int n = 0;
        while (why[n] && n < errCap - 1) { err[n] = why[n]; n++; }
        err[n] = '\0';
    }
    return -1;
}

/* ---- bringing a process to the front -------------------------------- */

int shproc_activate(long pid, char *err, int errCap) {
    ProcessSerialNumber psn, self;
    const char *why;
    OSErr e;

    if (!mac_has_procmgr()) { why = "needs System 7"; goto fail; }
    if (!psn_for_pid(pid, &psn)) { why = "no such program"; goto fail; }

    if (GetCurrentProcess(&self) == noErr &&
        self.lowLongOfPSN == psn.lowLongOfPSN &&
        self.highLongOfPSN == psn.highLongOfPSN)
        return 0;                   /* already here; nothing to do */

    e = SetFrontProcess(&psn);
    if (e == noErr) return 0;
    why = (e == procNotFound) ? "that program has gone"
                              : "the system would not switch to it";

fail:
    if (err && errCap > 0) {
        int n = 0;
        while (why[n] && n < errCap - 1) { err[n] = why[n]; n++; }
        err[n] = '\0';
    }
    return 1;
}
