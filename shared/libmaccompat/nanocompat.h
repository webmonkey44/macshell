/*
 * nanocompat.h -- the POSIX surface a curses editor expects, for
 * Classic Mac OS. Original to this project; permissive licence.
 *
 * SIZED FROM MEASUREMENT of what nano actually references:
 *
 *   regexec      17 refs, 4 files   search, replace AND highlighting
 *   sigaction    17 refs, 2 files   SIGWINCH, suspend, job control
 *   unlink       10 refs
 *   getenv        9 refs
 *   tcgetattr/setattr 15 refs       terminal setup
 *   fork/pipe/waitpid/execvp        running a shell command
 *   getpwuid/geteuid                the home directory, for the rc file
 *
 * These fall into three groups, and the honest treatment differs:
 *
 * 1. REAL, and implemented here.
 *    regcomp/regexec/regfree over this project's BRE matcher;
 *    getpwuid/geteuid returning a fixed identity; getenv over a small
 *    table. These have meaningful answers on a Mac.
 *
 * 2. MEANINGLESS, and honestly stubbed.
 *    tcgetattr/tcsetattr -- curses owns the screen and there is no
 *    line discipline; sigaction -- there are no signals. These return
 *    success because failing them would make the editor conclude the
 *    terminal is broken.
 *
 * 3. IMPOSSIBLE, and must be COMPILED OUT rather than faked.
 *    fork, execvp, pipe, waitpid. There is no second process. A stub
 *    that returns -1 would leave the editor offering menu items that
 *    silently do nothing, which is worse than not offering them:
 *    build with NO_PIPES / NO_SPELLER and the features disappear.
 *
 * That third group is the important one. Faking a process model is how
 * a port ends up looking finished while behaving strangely.
 */
#pragma once

#include <stddef.h>

/* ---- 1. regex, over the project's BRE matcher --------------------- */

/* re_nsub is part of POSIX regex_t and nano's search.c reads it. The
 * matcher has no capture groups, so it is always zero -- but the
 * member must exist or the code does not compile. Found by building
 * nano, not by reading the header. */
typedef struct {
    const char *pattern;
    int         cflags;
    size_t      re_nsub;      /* always 0: no capture groups */
} regex_t;
/* regoff_t is part of the POSIX regex interface and nano casts to it
 * directly. long matches what regmatch_t holds. */
typedef long regoff_t;

typedef struct { regoff_t rm_so, rm_eo; } regmatch_t;

#define REG_EXTENDED 1
#define REG_ICASE    2
#define REG_NOSUB    4
#define REG_NEWLINE  8
#define REG_NOTBOL   16
#define REG_NOMATCH  1

/* REG_STARTEND is a BSD extension, not POSIX, and nano uses it to
 * search a SUBSTRING: rm_so and rm_eo are inputs marking the range to
 * examine rather than outputs.
 *
 * It is accepted and IGNORED here -- the whole string is searched.
 * That is a real behavioural difference and worth stating: nano uses
 * it to avoid matching past a line's end when the buffer holds
 * embedded nulls, so a search could report a match slightly beyond
 * the intended range. Honouring it properly means teaching the matcher
 * about bounded input, which is a change to shregex rather than a
 * constant here. */
#define REG_STARTEND 4

int  regcomp(regex_t *re, const char *pattern, int cflags);
int  regexec(const regex_t *re, const char *s, size_t nmatch,
             regmatch_t *pmatch, int eflags);
void regfree(regex_t *re);
size_t regerror(int code, const regex_t *re, char *buf, size_t cap);

/* ---- 2. identity and environment ---------------------------------- */

struct passwd {
    char *pw_name;
    char *pw_dir;
    char *pw_shell;
};

struct passwd *getpwuid(int uid);
struct passwd *getpwnam(const char *name);
/* geteuid/getuid are NOT declared here. newlib's <sys/unistd.h>
 * declares them, and as uid_t -- which is `unsigned short` there, not
 * int. A declaration of ours disagreeing on the return type is a hard
 * error, and that is exactly what happened once the REAL headers were
 * used for testing. The definitions live in posixfs.c, which includes
 * <unistd.h> and so uses whatever type newlib says. */

/* getenv over a small fixed table: HOME is the boot volume, SHELL is
 * macsh, TERM is a name no terminfo will be consulted for. */
char *mac_getenv(const char *name);
#ifndef NANOCOMPAT_NO_GETENV_MACRO
#define getenv(n) mac_getenv(n)
#endif

/* ---- 3. terminal and signals: accepted, no effect ----------------- */

struct termios { unsigned long c_iflag, c_oflag, c_cflag, c_lflag; };
int tcgetattr(int fd, struct termios *t);
int tcsetattr(int fd, int actions, const struct termios *t);
int tcflush(int fd, int queue);
int isatty(int fd);

struct sigaction { void (*sa_handler)(int); unsigned long sa_mask; int sa_flags; };
int sigaction(int sig, const struct sigaction *act, struct sigaction *old);
int sigemptyset(unsigned long *set);
int sigfillset(unsigned long *set);
int sigaddset(unsigned long *set, int sig);
int sigprocmask(int how, const unsigned long *set, unsigned long *old);
int kill(int pid, int sig);

/* Signal numbers. The usual Unix values, so any arithmetic or table
 * indexing behaves as the author expected -- but nothing on Classic
 * Mac OS ever raises them.
 *
 * SIGSEGV and SIGABRT matter to nano in particular: it installs
 * handlers for them so that a crash can still write the buffer out.
 * That safety net cannot work here -- there is no signal to catch a
 * bus error with, and a crash takes the application with it as it
 * always did on a Mac. The constants exist so the code compiles; the
 * handlers are simply never called. */
#define SIGHUP    1
#define SIGINT    2
#define SIGQUIT   3
#define SIGILL    4
#define SIGABRT   6
#define SIGFPE    8
#define SIGKILL   9
#define SIGSEGV  11
#define SIGPIPE  13
#define SIGALRM  14
#define SIGTERM  15
#define SIGCONT  19
#define SIGTSTP  20
#define SIGTTIN  21
#define SIGTTOU  22
#define SIGWINCH 28

#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_BLOCK 0
#define SIG_UNBLOCK 1
#define SIG_SETMASK 2

/* sigaction flags -- accepted and ignored, like the handlers they
 * qualify. */
#define SA_ONSTACK   0x0001
#define SA_RESTART   0x0002
#define SA_RESETHAND 0x0004
#define SA_NODEFER   0x0010
#define SA_SIGINFO   0x0040

#define TCSANOW 0
#define TCSAFLUSH 2

/* ---- 4. filesystem odds and ends ---------------------------------- */

char *realpath(const char *path, char *resolved);
int   lstat_is_link(const char *path);      /* HFS aliases are not links */

/* ---- what is NOT here, on purpose --------------------------------
 * fork, execvp, pipe, waitpid. Build nano with NO_PIPES and
 * NO_SPELLER; do not stub them.
 */
