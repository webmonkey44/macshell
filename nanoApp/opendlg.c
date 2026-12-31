/*
 * opendlg.c -- the standard Open dialog, answering nano's filename
 * prompt on the user's behalf.
 *
 * WHY THIS IS NOT A PATCH TO NANO. nano asks for a filename by drawing
 * a prompt along the bottom of the screen and reading keystrokes. So
 * this shows the Macintosh dialog, and then TYPES the answer: the
 * chord that opens the prompt, the pathname, and Return. nano cannot
 * tell the difference, and the port keeps its zero-modified-lines
 * property.
 *
 * SFGetFile, not StandardGetFile. StandardGetFile is System 7 and
 * returns a tidy FSSpec; SFGetFile exists from System 6, which is what
 * the 68k build claims to support, and System 7 quietly gives it the
 * modern dialog anyway. The cost is that the reply names a working
 * directory rather than a folder, so the path has to be walked out by
 * hand below.
 */

#include <MacTypes.h>
#include <Files.h>
#include <StandardFile.h>

#include <string.h>

#include "shellfs.h"        /* SH_PATH_MAX, so one limit governs */
#include "opendlg.h"

/* The File Manager's fixed directory IDs. Named rather than written as
 * 1 and 2 at the point of use. */
#define ROOT_DIR_ID    2L   /* fsRtDirID: the volume's root folder   */
#define ROOT_PARENT_ID 1L   /* fsRtParID: the root folder's "parent" */

#define MAX_DEPTH 24

/* One catalogue lookup: the name of a directory, and its parent. */
static int DirNameAndParent(short vref, long dirID, Str255 name, long *parent) {
    CInfoPBRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.dirInfo.ioNamePtr   = name;
    pb.dirInfo.ioVRefNum   = vref;
    pb.dirInfo.ioDrDirID   = dirID;
    pb.dirInfo.ioFDirIndex = -1;        /* look up BY dirID, not by index */
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    *parent = pb.dirInfo.ioDrParID;
    return 1;
}

/* Appends a Pascal name, swapping the two separator characters.
 *
 * THE SWAP MIRRORS unix_to_hfs() IN shellfs_mac.c, and has to: HFS
 * separates with ':' and permits '/' inside a name, which is exactly
 * the reverse of the Unix convention this project's paths use. A file
 * genuinely called "9/10" on the desktop is "9:10" in a path here, and
 * the shell converts it back on the way to the File Manager. Leaving
 * the swap out would produce a path that resolves to nothing. */
static int AppendName(char *out, int *len, int cap, ConstStr255Param p) {
    int i, n = p[0];
    if (*len + n + 1 >= cap) return 0;
    for (i = 1; i <= n; i++) {
        char c = (char)p[i];
        if (c == '/')      c = ':';
        else if (c == ':') c = '/';
        out[(*len)++] = c;
    }
    out[*len] = '\0';
    return 1;
}

int open_dialog(char *buf, int cap) {
    SFReply    reply;
    SFTypeList types;
    Point      where;
    short      vref;
    long       dirID;
    Str255     comp[MAX_DEPTH];
    int        depth = 0, i, len = 0;

    if (!buf || cap < 8) return 0;

    /* Centred-ish. SFGetFile takes the top-left of the dialog, and
     * these are the coordinates Inside Macintosh itself suggests. */
    where.h = 80;
    where.v = 80;

    /* -1 types means "every file". A text-only filter would hide
     * exactly the files a programmer's editor is most often pointed
     * at -- makefiles, source with no type set, anything copied from
     * another machine.
     *
     * The list is CLEARED even so. With numTypes -1 the Standard File
     * Package never looks at it, but handing a Toolbox call a pointer
     * to an uninitialised array on that assurance is a bet on
     * somebody else's code, and the compiler was right to say so. */
    memset(types, 0, sizeof(types));
    SFGetFile(where, "\p", (FileFilterUPP)0, -1, types, (DlgHookUPP)0, &reply);
    if (!reply.good) return 0;

    /* reply.vRefNum is a WORKING DIRECTORY reference, not a volume
     * one -- that is the price of SFGetFile over StandardGetFile.
     * PBGetWDInfo turns it into a real volume plus a directory ID. If
     * it is not a working directory the call fails, and the value was
     * already a plain volume reference, so the root is the answer. */
    {
        WDPBRec wd;
        memset(&wd, 0, sizeof(wd));
        wd.ioVRefNum = reply.vRefNum;
        if (PBGetWDInfoSync(&wd) == noErr) {
            vref  = wd.ioWDVRefNum;
            dirID = wd.ioWDDirID;
        } else {
            vref  = reply.vRefNum;
            dirID = ROOT_DIR_ID;
        }
    }

    /* Walk up to the volume, collecting folder names. The volume's own
     * name comes out of the same call at ROOT_DIR_ID, which is why the
     * loop stops after recording it rather than before. */
    while (depth < MAX_DEPTH) {
        long parent;
        if (!DirNameAndParent(vref, dirID, comp[depth], &parent)) return 0;
        depth++;
        if (dirID == ROOT_DIR_ID || parent == ROOT_PARENT_ID) break;
        dirID = parent;
    }

    /* Assemble outermost-first: "/Volume/folder/.../file". */
    for (i = depth - 1; i >= 0; i--) {
        if (len + 1 >= cap) return 0;
        buf[len++] = '/';
        buf[len] = '\0';
        if (!AppendName(buf, &len, cap, comp[i])) return 0;
    }
    if (len + 1 >= cap) return 0;
    buf[len++] = '/';
    buf[len] = '\0';
    if (!AppendName(buf, &len, cap, reply.fName)) return 0;

    return 1;
}
