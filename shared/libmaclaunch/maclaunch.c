/*
 * maclaunch.c -- see maclaunch.h. Original to this project.
 */

#include "maclaunch.h"

/* The Segment Loader's CountAppFiles is 68k machinery. Under CFM on
 * PowerPC there is no AppFile and no SegLoad.h -- which is what broke
 * the PowerPC build while 68k compiled cleanly. A CFM application
 * receives its documents through the kAEOpenDocuments Apple Event
 * instead, and every CFM machine runs System 7 or later, so that is
 * available there.
 *
 * Until that is written, PowerPC reports no launch documents: nano
 * opens on an empty buffer and ^R still works. That is a missing
 * convenience, not a broken editor, and it is stated here rather than
 * left as a silent difference between the two architectures. */
#if defined(MAC_PORT) && defined(TARGET_CPU_68K)

#include <MacTypes.h>
#include <Files.h>
#include <SegLoad.h>
#include <string.h>

#define MAX_DOCS 8
#define PATH_MAX_LEN 255

static char gPaths[MAX_DOCS][PATH_MAX_LEN + 1];
static int  gCount = -1;          /* -1 = not yet asked */

/* Builds a Unix-style path for a file, by walking from its directory
 * up to the volume root. PBGetCatInfo reports each directory's parent
 * in ioDrParID, so the path is assembled backwards and reversed.
 *
 * The separator swap is applied per component: a '/' inside a
 * Macintosh name is a literal character and becomes ':' here, exactly
 * as in the shell's filesystem layer. */
static int BuildPath(short vRefNum, long dirID, const Str255 fileName,
                     char *out, int cap) {
    char parts[16][64];
    int nparts = 0, i, len = 0;
    CInfoPBRec pb;
    Str255 name;

    /* the leaf */
    {
        int n = fileName[0], k;
        if (n > 63) n = 63;
        for (k = 0; k < n; k++) {
            char c = (char)fileName[k + 1];
            parts[0][k] = (c == '/') ? ':' : c;
        }
        parts[0][n] = '\0';
        nparts = 1;
    }

    /* walk up to the root */
    while (dirID != 2 && nparts < 16) {       /* 2 = fsRtDirID */
        memset(&pb, 0, sizeof(pb));
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vRefNum;
        pb.hFileInfo.ioDirID = dirID;
        pb.hFileInfo.ioFDirIndex = -1;        /* the directory itself */
        if (PBGetCatInfoSync(&pb) != noErr) break;
        {
            int n = name[0], k;
            if (n > 63) n = 63;
            for (k = 0; k < n; k++) {
                char c = (char)name[k + 1];
                parts[nparts][k] = (c == '/') ? ':' : c;
            }
            parts[nparts][n] = '\0';
            nparts++;
        }
        dirID = pb.dirInfo.ioDrParID;
    }

    /* the volume name sits above the root */
    {
        HParamBlockRec vp;
        memset(&vp, 0, sizeof(vp));
        vp.volumeParam.ioNamePtr = name;
        vp.volumeParam.ioVRefNum = vRefNum;
        vp.volumeParam.ioVolIndex = 0;        /* by vRefNum */
        if (PBHGetVInfoSync(&vp) == noErr && nparts < 16) {
            int n = name[0], k;
            if (n > 63) n = 63;
            for (k = 0; k < n; k++) {
                char c = (char)name[k + 1];
                parts[nparts][k] = (c == '/') ? ':' : c;
            }
            parts[nparts][n] = '\0';
            nparts++;
        }
    }

    /* reverse into "/volume/folder/leaf" */
    out[0] = '\0';
    for (i = nparts - 1; i >= 0; i--) {
        int n = (int)strlen(parts[i]);
        if (len + n + 2 > cap) break;
        out[len++] = '/';
        memcpy(out + len, parts[i], (size_t)n);
        len += n;
    }
    out[len] = '\0';
    return len > 0 ? 0 : -1;
}

static void Collect(void) {
    short count = 0, msg = 0;
    short i;
    AppFile af;
    WDPBRec wd;
    Str255 vname;

    gCount = 0;
    CountAppFiles(&msg, &count);
    /* msg == 1 is "print these"; only an open request is handled, and
     * printing is declined by simply not acting on it. */
    if (msg != 0 || count <= 0) return;

    for (i = 1; i <= count && gCount < MAX_DOCS; i++) {
        GetAppFiles(i, &af);
        /* af.vRefNum is a WORKING DIRECTORY reference, not a volume
         * one. PBGetWDInfo turns it into the real volume and directory,
         * without which the path would be built against the wrong
         * place. */
        memset(&wd, 0, sizeof(wd));
        wd.ioNamePtr = vname;
        wd.ioVRefNum = af.vRefNum;
        wd.ioWDIndex = 0;
        if (PBGetWDInfoSync(&wd) == noErr) {
            if (BuildPath(wd.ioWDVRefNum, wd.ioWDDirID, af.fName,
                          gPaths[gCount], PATH_MAX_LEN) == 0)
                gCount++;
        }
    }
}

int mac_launch_count(void) {
    if (gCount < 0) Collect();
    return gCount;
}

const char *mac_launch_path(int index) {
    if (gCount < 0) Collect();
    if (index < 0 || index >= gCount) return (const char *)0;
    return gPaths[index];
}

void mac_launch_done(void) { ClrAppFiles(0); }

#else   /* PowerPC/CFM, or a host build with a real command line */

int         mac_launch_count(void)          { return 0; }
const char *mac_launch_path(int i)          { (void)i; return (const char *)0; }
void        mac_launch_done(void)           { }

#endif

int mac_launch_argv(const char *progname, char **argv, int max) {
    int n = 0, i, count;
    if (max < 1) return 0;
    argv[n++] = (char *)progname;
    count = mac_launch_count();
    for (i = 0; i < count && n < max; i++) {
        const char *p = mac_launch_path(i);
        if (p) argv[n++] = (char *)p;
    }
    if (count > 0) mac_launch_done();
    return n;
}
