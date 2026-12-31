/*
 * nanocompat.c -- see nanocompat.h. Original to this project.
 */

#define NANOCOMPAT_NO_GETENV_MACRO
#include "nanocompat.h"
#include "shregex.h"
#include <string.h>

/* ---- regex --------------------------------------------------------
 *
 * Built on this project's BRE matcher, which already backs grep and
 * sed. It supports ^ $ . * and bracket expressions; it does NOT
 * support back-references, intervals or alternation.
 *
 * REG_EXTENDED is accepted and ignored, which is a real limitation
 * worth stating rather than hiding: an ERE-only pattern such as
 * "a|b" will not match. It fails to match rather than matching
 * something unintended, so a search quietly finds nothing instead of
 * finding the wrong thing.
 */

int regcomp(regex_t *re, const char *pattern, int cflags) {
    if (!re || !pattern) return REG_NOMATCH;
    re->pattern = pattern;      /* the caller owns the string, as POSIX allows */
    re->cflags = cflags;
    re->re_nsub = 0;            /* the matcher has no capture groups */
    return 0;
}

int regexec(const regex_t *re, const char *s, size_t nmatch,
            regmatch_t *pmatch, int eflags) {
    int start = 0, len = 0;
    (void)eflags;
    if (!re || !s) return REG_NOMATCH;
    if (!shre_find(re->pattern, s, &start, &len)) return REG_NOMATCH;
    if (nmatch > 0 && pmatch) {
        pmatch[0].rm_so = start;
        pmatch[0].rm_eo = start + len;
        /* No capture groups: the matcher has none. Reporting -1 is the
         * documented way to say a group did not participate, so a
         * caller reading pmatch[1] gets a defined answer. */
        {
            size_t i;
            for (i = 1; i < nmatch; i++) {
                pmatch[i].rm_so = -1;
                pmatch[i].rm_eo = -1;
            }
        }
    }
    return 0;
}

void regfree(regex_t *re) { if (re) re->pattern = 0; }

size_t regerror(int code, const regex_t *re, char *buf, size_t cap) {
    const char *msg = (code == REG_NOMATCH) ? "no match"
                                            : "unsupported pattern";
    (void)re;
    if (buf && cap) {
        strncpy(buf, msg, cap - 1);
        buf[cap - 1] = '\0';
    }
    return strlen(msg) + 1;
}

/* ---- identity and environment ------------------------------------ */

static struct passwd gPw = { "mac", "/", "/bin/macsh" };

struct passwd *getpwuid(int uid)          { (void)uid;  return &gPw; }
struct passwd *getpwnam(const char *name) { (void)name; return &gPw; }


/* A small fixed table. There is no environment on Classic Mac OS, and
 * inventing one would be misleading; these are the few names an editor
 * genuinely asks for. HOME is "/" -- the synthetic root -- so an rc
 * file is looked for somewhere that exists. */
char *mac_getenv(const char *name) {
    if (!name) return 0;
    if (strcmp(name, "HOME") == 0)  return "/";
    if (strcmp(name, "SHELL") == 0) return "/bin/macsh";
    if (strcmp(name, "TERM") == 0)  return "macscreen";
    if (strcmp(name, "PWD") == 0)   return "/";
    return 0;
}

/* ---- terminal and signals ----------------------------------------
 *
 * All succeed. There is no line discipline to read or set, and no
 * signals to install. Returning failure would make a curses editor
 * decide the terminal is unusable and refuse to start, which is a
 * worse answer than "done, nothing to do".
 */

int tcgetattr(int fd, struct termios *t) {
    (void)fd;
    if (t) memset(t, 0, sizeof(*t));
    return 0;
}
int tcsetattr(int fd, int a, const struct termios *t) { (void)fd;(void)a;(void)t; return 0; }
int tcflush(int fd, int q) { (void)fd; (void)q; return 0; }
int isatty(int fd) { (void)fd; return 1; }   /* the window is the terminal */

int sigaction(int sig, const struct sigaction *act, struct sigaction *old) {
    (void)sig; (void)act;
    if (old) memset(old, 0, sizeof(*old));
    return 0;
}
int sigemptyset(unsigned long *set) { if (set) *set = 0; return 0; }
int sigfillset(unsigned long *set)  { if (set) *set = ~0UL; return 0; }
int sigaddset(unsigned long *set, int sig) { if (set) *set |= (1UL << (sig & 31)); return 0; }
int sigprocmask(int how, const unsigned long *set, unsigned long *old) {
    (void)how; (void)set;
    if (old) *old = 0;
    return 0;
}
int kill(int pid, int sig) { (void)pid; (void)sig; return -1; }

/* ---- filesystem --------------------------------------------------- */

/* The shell's paths are already absolute and already normalised by
 * sh_resolve, so there is nothing left to canonicalise. */
char *realpath(const char *path, char *resolved) {
    if (!path) return 0;
    if (!resolved) return (char *)path;
    strcpy(resolved, path);
    return resolved;
}

/* HFS aliases are not symbolic links: they are resolved by the Finder,
 * not the File Manager, and nothing here follows them. Answering "no"
 * is correct rather than evasive. */
int lstat_is_link(const char *path) { (void)path; return 0; }

/* ---- libgen -------------------------------------------------------
 *
 * Retro68 SHIPS <libgen.h> -- it declares basename() and dirname() --
 * but newlib has no implementation of either, so the declarations link
 * to nothing. nano uses both in its lockfile handling (files.c), which
 * is not optional, so they are implemented here rather than switched
 * off.
 *
 * These are the XPG versions, the ones <libgen.h> declares: they take a
 * WRITABLE string and may modify it in place, and may return a pointer
 * into it. That is why both take `char *` and not `const char *`.
 */

/* Writable, because callers are entitled to modify what these return
 * and a string literal is not. One buffer each, since a caller may
 * hold both results at once -- nano does exactly that, on line 244 of
 * files.c, where dirname() and basename() feed the same snprintf. */
static char gDot[]   = ".";
static char gSlash[] = "/";

char *dirname(char *path) {
    char *slash;

    if (!path || !*path) return gDot;

    /* Trailing slashes are not part of the name: "/a/b/" is "/a". */
    slash = path + strlen(path) - 1;
    while (slash > path && *slash == '/') *slash-- = '\0';

    slash = strrchr(path, '/');
    if (!slash) return gDot;            /* no directory part at all */
    if (slash == path) return gSlash;   /* the root itself */

    /* Collapse any run of slashes before truncating, so "/a//b" gives
     * "/a" rather than "/a/". */
    while (slash > path && slash[-1] == '/') slash--;
    *slash = '\0';
    return path;
}

char *basename(char *path) {
    char *slash;

    if (!path || !*path) return gDot;

    slash = path + strlen(path) - 1;
    while (slash > path && *slash == '/') *slash-- = '\0';

    /* A path of nothing but slashes IS the root, and its basename is
     * "/" -- the loop above stops at path[0] and leaves it intact. */
    if (path[0] == '/' && path[1] == '\0') return gSlash;

    slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* ---- descriptors ---------------------------------------------------
 *
 * There is no descriptor table to duplicate into. nano calls this in
 * exactly one place -- reconnect_and_store_state(), after reading a
 * piped stdin -- and gets there only if open("/dev/tty") succeeded,
 * which it cannot on Classic Mac OS. So this exists to satisfy the
 * linker on a path that is unreachable, and reports failure rather
 * than claiming a duplication that did not happen. */
int dup2(int oldfd, int newfd) { (void)oldfd; (void)newfd; return -1; }
