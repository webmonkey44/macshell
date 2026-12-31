/*
 * posixopen.c -- open(), close() and fdopen() over the shell's
 * filesystem layer, plus optional Macintosh line-ending translation.
 *
 * WHY THIS EXISTS AT ALL.
 *
 * Retro68's newlib HAS an open(), so nano linked and appeared fine --
 * and could not open a single file. The reason is that this project
 * has two different ideas of what a path is. stat() here goes through
 * shfs_stat, which speaks the shell's Unix-style paths ("/disk/dir/f")
 * and converts them to HFS; newlib's open() knows nothing about that
 * and receives a path it cannot resolve. nano's open_file() calls
 * stat() and then open(), so the first succeeded, the second failed,
 * and the editor reported that a file it had just confirmed the
 * existence of could not be read.
 *
 * So open() joins stat() in going through shfs_*, and there is once
 * again ONE path-resolution implementation rather than two that
 * disagree. shfs_fopen is what does the real work; it already knows
 * that the File Manager wants the default directory pointed at the
 * parent before the leaf is opened, which is knowledge this file has
 * no business duplicating.
 *
 * LINE ENDINGS.
 *
 * Classic Mac OS ends a line with CR. Unix uses LF. Modern nano cannot
 * help: its format enum is { UNSPECIFIED, NIX_FILE, DOS_FILE } -- the
 * MAC_FILE case was removed upstream, so nano can read and write LF and
 * CRLF and nothing else. A Mac text file opened in it is therefore one
 * enormous line, and a file written by it is unreadable to every other
 * Macintosh application.
 *
 * Translation is done HERE, at the file boundary, where it is
 * invisible to nano: reading converts CR to LF, writing converts back.
 * It is a user setting (Keys menu, saved in nano.ini) and defaults OFF,
 * because guessing wrong about a file's format is worse than leaving
 * it alone.
 */

#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* newlib's own, for the O_* bits. Included rather than hand-defined:
 * this port has already been bitten by a header written from
 * assumptions, and O_APPEND, O_CREAT, O_TRUNC and O_EXCL are spelled
 * here as _FAPPEND and friends, not as the round numbers one would
 * guess. */
#include <fcntl.h>

#include "shellfs.h"

/* Set by the frontend from the saved preference. */
static int gMacEol;

void posix_set_mac_eol(int on) { gMacEol = on; }
int  posix_get_mac_eol(void)   { return gMacEol; }

/* ---- the descriptor table -----------------------------------------
 *
 * A fixed pool, no allocation, matching shellfs.h's policy. nano holds
 * one file open at a time plus a backup; four is generous.
 *
 * Descriptors start at 3 so they cannot be confused with the standard
 * streams, which nano checks against. */
#define MAXFD    4
#define FD_BASE  3

typedef struct {
    int   used;
    FILE *fp;
    int   writing;
    int   translate;                  /* convert on the way out */
    char  path[SH_PATH_MAX + 1];
} Slot;

static Slot gSlots[MAXFD];

static Slot *SlotForFd(int fd) {
    int i = fd - FD_BASE;
    if (i < 0 || i >= MAXFD || !gSlots[i].used) return 0;
    return &gSlots[i];
}

/* ---- translation ---------------------------------------------------
 *
 * Whole-file passes rather than stream filters. A Macintosh text file
 * is small, the alternative is a buffered translating layer under
 * stdio that newlib gives no clean way to install, and doing it in one
 * pass keeps the failure modes obvious.
 */

/* A scratch name beside the target, so the temporary lands on the same
 * volume as the file it will replace -- shfs_rename cannot move across
 * volumes, and a temp file in some other folder would strand the save.
 *
 * shellfs.h has no tmpname of its own; this builds one by replacing
 * the leaf, which is all that is needed. */
static int MakeTempName(const char *path, char *out, size_t cap) {
    const char *slash = strrchr(path, '/');
    size_t dirLen = slash ? (size_t)(slash - path) + 1 : 0;
    static const char leaf[] = "nano.tmp";

    if (dirLen + sizeof(leaf) > cap) return 0;
    memcpy(out, path, dirLen);
    memcpy(out + dirLen, leaf, sizeof(leaf));
    return 1;
}

/* Reading: rewrite the file into a temporary one with CR turned into
 * LF, and hand back a stream on that. CRLF collapses to a single LF so
 * a DOS file does not gain blank lines. */
static FILE *OpenTranslatedForRead(const char *path, char *tmpOut, size_t cap) {
    FILE *src, *tmp;
    int c, prev = 0, sawCR = 0;

    src = shfs_fopen(path, "rb");
    if (!src) return 0;

    /* Look first: a file that is already LF-terminated must not be
     * copied for nothing, and must not be mistaken for a Mac file. */
    while ((c = fgetc(src)) != EOF) {
        if (c == '\r') { sawCR = 1; break; }
        if (c == '\n') break;          /* LF first: a Unix file */
    }
    rewind(src);
    if (!sawCR) return src;            /* nothing to translate */

    if (!MakeTempName(path, tmpOut, cap)) { fclose(src); return 0; }
    tmp = shfs_fopen(tmpOut, "wb");
    if (!tmp) { fclose(src); return 0; }

    while ((c = fgetc(src)) != EOF) {
        if (c == '\n' && prev == '\r') { prev = c; continue; }  /* CRLF */
        fputc(c == '\r' ? '\n' : c, tmp);
        prev = c;
    }
    fclose(tmp);
    fclose(src);

    return shfs_fopen(tmpOut, "rb");
}

/* Writing: after nano has closed the stream, rewrite the file with LF
 * turned into CR. */
static void TranslateFileToMac(const char *path) {
    char tmp[SH_PATH_MAX + 1];
    FILE *src, *dst;
    int c;

    if (!MakeTempName(path, tmp, sizeof(tmp))) return;

    src = shfs_fopen(path, "rb");
    if (!src) return;
    dst = shfs_fopen(tmp, "wb");
    if (!dst) { fclose(src); return; }

    while ((c = fgetc(src)) != EOF)
        fputc(c == '\n' ? '\r' : c, dst);

    fclose(src);
    fclose(dst);

    /* Replace the original. If the rename fails the temporary is left
     * behind rather than the original destroyed -- the file the user
     * asked to save is the one thing that must survive a failure. */
    if (shfs_unlink(path) == 0)
        shfs_rename(tmp, path);
    else
        shfs_unlink(tmp);
}

/* ---- open / close / fdopen ----------------------------------------- */

int open(const char *path, int flags, ...) {
    int i;
    Slot *s;
    const char *mode;
    int writing = (flags & (O_WRONLY | O_RDWR)) != 0;

    if (!path) return -1;

    for (i = 0; i < MAXFD; i++) if (!gSlots[i].used) break;
    if (i == MAXFD) return -1;
    s = &gSlots[i];
    memset(s, 0, sizeof(*s));

    if (writing)
        mode = (flags & O_APPEND) ? "ab" : "wb";
    else
        mode = "rb";

    /* O_EXCL means "fail if it is already there", and nano uses it for
     * the emergency save so an existing file is never clobbered. */
    if (writing && (flags & O_EXCL)) {
        ShDirEnt e;
        if (shfs_stat(path, &e) == 0) return -1;
    }

    if (writing) {
        s->fp = shfs_fopen(path, mode);
        s->translate = gMacEol;
    } else if (gMacEol) {
        char unused[SH_PATH_MAX + 1];
        s->fp = OpenTranslatedForRead(path, unused, sizeof(unused));
    } else {
        s->fp = shfs_fopen(path, mode);
    }
    if (!s->fp) return -1;

    s->used = 1;
    s->writing = writing;
    strncpy(s->path, path, SH_PATH_MAX);
    s->path[SH_PATH_MAX] = '\0';
    return FD_BASE + i;
}

/* nano opens a file and immediately wraps it in a stream, so the
 * stream this layer already holds is simply handed over. */
FILE *fdopen(int fd, const char *mode) {
    Slot *s = SlotForFd(fd);
    (void)mode;
    return s ? s->fp : 0;
}

/* ---- sitting in front of fclose ------------------------------------
 *
 * nano finishes writing a file with fclose(), not close(), so that is
 * where the translation pass has to run -- and where the descriptor
 * slot has to be released, or four saves would exhaust the table.
 *
 * THE TWO TOOLCHAINS NEED DIFFERENT MECHANISMS, established by trying
 * both rather than by reasoning about them:
 *
 *   68k   Defining fclose FAILS -- newlib's fclose.o is pulled in
 *         regardless and the link reports "multiple definition of
 *         `fclose'". The linker's --wrap works.
 *
 *   PPC   --wrap FAILS -- CFM's function descriptors leave an
 *         undefined ".__real_fclose" behind. Defining fclose outright
 *         works, because this linker takes ours and never pulls
 *         newlib's.
 *
 * Both routes end at _fclose_r, which is the function newlib's own
 * fclose wraps, so nothing is bypassed either way. */
#include <reent.h>

#ifdef TARGET_CPU_PPC
#define FCLOSE_HOOK      fclose
#define REAL_FCLOSE(fp)  _fclose_r(_REENT, (fp))
#else
#define FCLOSE_HOOK      __wrap_fclose
#define REAL_FCLOSE(fp)  _fclose_r(_REENT, (fp))
#endif

int close(int fd) {
    Slot *s = SlotForFd(fd);
    if (!s) return -1;
    if (s->fp) REAL_FCLOSE(s->fp);
    if (s->writing && s->translate) TranslateFileToMac(s->path);
    s->used = 0;
    return 0;
}

/* fclose is intercepted because that -- not close() -- is how nano
 * finishes writing a file, and the translation pass can only run once
 * the bytes are actually on disk.
 *
 * THE NAME COMES FROM FCLOSE_HOOK, which is the whole point of the
 * macro above: on 68k this function is __wrap_fclose and the linker
 * redirects every call to it, on PowerPC it IS fclose and the linker
 * takes ours in place of newlib's. Spelling __wrap_fclose here
 * directly -- which is what this line said until now -- meant the
 * PowerPC build defined a function nothing ever called: nothing
 * intercepted fclose there, so a file saved by nano kept its Unix line
 * endings however $MACEOL was set, silently and only on that
 * architecture. The macro existed and was not used.
 *
 * A stream this layer did not hand out passes straight through, so the
 * rest of the program keeps newlib's behaviour exactly. */
int FCLOSE_HOOK(FILE *fp) {
    int i, rc;
    for (i = 0; i < MAXFD; i++) {
        Slot *s = &gSlots[i];
        if (!s->used || s->fp != fp) continue;
        rc = REAL_FCLOSE(fp);
        if (s->writing && s->translate) TranslateFileToMac(s->path);
        s->used = 0;
        return rc;
    }
    return REAL_FCLOSE(fp);
}
