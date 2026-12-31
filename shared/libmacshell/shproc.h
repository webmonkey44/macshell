/*
 * shproc.h -- the running processes, for ps, pstree and kill.
 *
 * WHAT A "PID" IS HERE. Classic Mac OS has no process IDs. It has
 * Process Serial Numbers, which are a pair of 32-bit words, and they
 * are not small friendly integers. The low word is unique among the
 * processes running at any moment and stays with a process for its
 * life, so that is what is reported as the pid -- a real identifier
 * rather than a row number, which matters because `kill` is handed one
 * after `ps` printed it.
 *
 * It is NOT stable across reboots and not comparable to a Unix pid;
 * nothing here pretends otherwise.
 *
 * WHAT KILLING MEANS. There is no way to terminate another application
 * on Classic Mac OS -- no signals, no process table to reach into. The
 * only mechanism is to ASK, by sending the 'quit' Apple Event the
 * Finder sends at shutdown. A well-behaved application saves and exits;
 * one with an unsaved document will put up a dialog and wait, which is
 * the correct behaviour and not a failure. An application that ignores
 * the event cannot be killed at all, and shproc_quit says so rather
 * than pretending.
 */
#ifndef BSD2MAC_SHPROC_H
#define BSD2MAC_SHPROC_H

#define SHPROC_NAME_MAX 63

typedef struct {
    long pid;                       /* low word of the PSN; see above */
    long launcher;                  /* pid of whatever started it, or 0 */
    char name[SHPROC_NAME_MAX + 1];
    char creator[5];                /* four-character signature */
    long sizeK;                     /* partition size, KB */
    long freeK;                     /* unused within it, KB */
    /* Where the partition SITS in memory, from processLocation.
     *
     * This is the whole of a Classic Mac OS process's memory layout:
     * one contiguous block holding the application heap, the A5 world
     * and the stack, carved out of the System heap at launch. There is
     * no virtual memory to map, no separate text and data segments at
     * distinct addresses -- so `base`, `sizeK` and `freeK` describe it
     * completely, which is why /proc/<pid>/maps here is three lines
     * rather than thirty. */
    unsigned long base;
    int  isSelf;
    int  isBackground;              /* no user interface of its own */
} ShProcInfo;

/* The walk's position. It carries a WHOLE Process Serial Number rather
 * than just the pid, and that is the point of it existing.
 *
 * A PSN is two 32-bit words. The pid above is only the LOW one, so
 * rebuilding a PSN from a pid means assuming the high word is zero --
 * and while every documented special value (kNoProcess, kSystemProcess,
 * kCurrentProcess) is a low-word value, three constants are not a
 * guarantee. An iterator that rebuilt the PSN each step would have
 * rested the whole enumeration on that assumption.
 *
 * Treat it as opaque; initialise with SHPROC_ITER_INIT. */
typedef struct {
    unsigned long hi, lo;
    int           started;
} ShProcIter;

#define SHPROC_ITER_INIT  { 0, 0, 0 }

/* Walks the process list. Returns 1 and fills `out` while there are
 * more.
 *
 *   ShProcIter it = SHPROC_ITER_INIT; ShProcInfo p;
 *   while (shproc_next(&it, &p)) { ... }
 */
int shproc_next(ShProcIter *iter, ShProcInfo *out);

/* Asks the process to quit. Returns 0 if the request was delivered --
 * which is not the same as the process having gone, and the caller
 * should say so. Non-zero writes a reason into `err`. */
int shproc_quit(long pid, char *err, int errCap);

/* Brings a process to the front -- task switching from the shell.
 *
 * SetFrontProcess is the whole mechanism. It is a request in the same
 * sense `kill` is: a cooperatively scheduled system switches when the
 * target next takes an event, not the instant this returns.
 *
 * Returns 0 on success, non-zero with a reason in `err`. */
int shproc_activate(long pid, char *err, int errCap);

/* What kind of code a process is running: "68k", "PPC", "68k+PPC" for a
 * fat binary, or "?" when it cannot be told.
 *
 * SEPARATE from shproc_next, and on purpose. Answering it means opening
 * the application's resource fork and counting resources -- 'CODE' for
 * 68k, 'cfrg' for a PowerPC fragment, both for a fat binary -- and
 * doing that for every process on every `ps` would make the common case
 * pay for the rare one. `ps -l` and /proc/<pid>/status ask; plain `ps`
 * does not.
 *
 * Returns 0 on success. */
int shproc_arch(long pid, char *out, int cap);

/* Reads `len` bytes from a process's memory at `offset` within its
 * partition. READ ONLY -- there is deliberately no write counterpart.
 *
 * Returns the number of bytes copied, or -1 with a reason in `err`.
 *
 * THE BOUNDS CHECK IS A SAFETY REQUIREMENT, NOT A COURTESY. Classic Mac
 * OS has one flat address space and no memory protection between
 * applications, so a bad pointer is not caught and turned into a signal
 * -- on a 68000 it is a bus error that takes the whole machine down,
 * and on later hardware it is a Sad Mac or silent corruption. So the
 * range is confined to the partition the Process Manager reports, and
 * anything outside it is refused rather than attempted.
 *
 * That is also why nothing here writes: the same flat address space
 * means a stray write would corrupt another running application, or the
 * System, with no way to undo it. */
int shproc_read(long pid, unsigned long offset, void *buf, int len,
                char *err, int errCap);

#endif /* BSD2MAC_SHPROC_H */
