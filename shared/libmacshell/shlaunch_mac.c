/*
 * shlaunch_mac.c -- see shlaunch.h. The Process Manager half.
 */

#include <MacTypes.h>
#include <Processes.h>
#include <Files.h>
#include <Gestalt.h>
#include <AppleEvents.h>
#include "mactrap.h"
#include <Folders.h>   /* FindFolder, kOnSystemDisk, kSystemFolderType */

#include <stdio.h>
#include <string.h>

#include "shellfs.h"
#include "shlaunch.h"
#include "vars.h"

int config_select(const char *path);
int config_set(const char *key, const char *value);

/* Must match CONFIG_HANDOFF in nanoApp/bindings.c. */
#define NANO_CONFIG  "nano.ini"
#define HANDOFF_KEY  "openfile"

#define ROOT_DIR_ID 2L

static void Copy(char *dst, int cap, const char *src) {
    int n = 0;
    if (!dst || cap <= 0) return;
    while (src[n] && n < cap - 1) { dst[n] = src[n]; n++; }
    dst[n] = '\0';
}

static void ToPascal(const char *s, Str255 out) {
    int n = 0;
    while (s[n] && n < 254) { out[n + 1] = (unsigned char)s[n]; n++; }
    out[0] = (unsigned char)n;
}

/* ---- locating things ----------------------------------------------- */

/* A shell path to an FSSpec. The separator swap comes from
 * shfs_hfs_path so there is still only one implementation of it. */
static int SpecFromPath(const char *path, FSSpec *out) {
    Str255 hfs;
    if (!path || !*path) return 0;
    if (shfs_hfs_path(path, hfs) != 0) return 0;
    return FSMakeFSSpec(0, 0, hfs, out) == noErr;
}

/* The folder THIS application lives in. Deliberately not the current
 * directory: the shell moves that around as the user changes folders,
 * so by the time a command runs it says nothing about where the
 * program was launched from. */
static int AppFolder(short *vref, long *dirID) {
    ProcessSerialNumber psn;
    ProcessInfoRec      info;
    FSSpec              spec;

    GetCurrentProcess(&psn);
    memset(&info, 0, sizeof(info));
    info.processInfoLength = sizeof(info);
    info.processAppSpec    = &spec;
    if (GetProcessInformation(&psn, &info) != noErr) return 0;
    *vref  = spec.vRefNum;
    *dirID = spec.parID;
    return 1;
}

/* The directory a folder sits in, so a search can step outward. */
static int ParentOf(short vref, long dirID, long *parent) {
    CInfoPBRec pb;
    Str255 name;
    memset(&pb, 0, sizeof(pb));
    pb.dirInfo.ioNamePtr   = name;
    pb.dirInfo.ioVRefNum   = vref;
    pb.dirInfo.ioDrDirID   = dirID;
    pb.dirInfo.ioFDirIndex = -1;
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    *parent = pb.dirInfo.ioDrParID;
    return 1;
}

/* A named folder on a volume's root -- "Applications", "Apple Extras". */
static int NamedFolder(short vref, const char *leaf, long *dirID) {
    CInfoPBRec pb;
    Str255 name;
    ToPascal(leaf, name);
    memset(&pb, 0, sizeof(pb));
    pb.dirInfo.ioNamePtr   = name;
    pb.dirInfo.ioVRefNum   = vref;
    pb.dirInfo.ioDrDirID   = ROOT_DIR_ID;
    pb.dirInfo.ioFDirIndex = 0;         /* by name, in that directory */
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    if ((pb.dirInfo.ioFlAttrib & 0x10) == 0) return 0;   /* not a folder */
    *dirID = pb.dirInfo.ioDrDirID;
    return 1;
}

/* Resolves a folder given as a shell path to its volume and directory
 * ID. "." means the folder the shell is currently in.
 *
 * A directory as an FSSpec names the directory ITSELF, so its dirID has
 * to be looked up before anything inside it can be addressed. */
static int FolderID(const char *dirPath, short *vref, long *dirID) {
    char full[SH_PATH_MAX + 1];
    FSSpec dirSpec;
    Str255 hfs, dn;
    CInfoPBRec pb;
    int n;

    if (!dirPath || !*dirPath) return 0;

    if (dirPath[0] == '.' && dirPath[1] == '\0') {
        if (shfs_getcwd(full, sizeof(full)) != 0) return 0;
    } else {
        n = 0;
        while (dirPath[n] && n < SH_PATH_MAX) { full[n] = dirPath[n]; n++; }
        full[n] = '\0';
    }

    if (shfs_hfs_path(full, hfs) != 0) return 0;
    if (FSMakeFSSpec(0, 0, hfs, &dirSpec) != noErr) return 0;

    memcpy(dn, dirSpec.name, (size_t)dirSpec.name[0] + 1);
    memset(&pb, 0, sizeof(pb));
    pb.dirInfo.ioNamePtr   = dn;
    pb.dirInfo.ioVRefNum   = dirSpec.vRefNum;
    pb.dirInfo.ioDrDirID   = dirSpec.parID;
    pb.dirInfo.ioFDirIndex = 0;
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    if ((pb.dirInfo.ioFlAttrib & 0x10) == 0) return 0;      /* not a folder */

    *vref  = dirSpec.vRefNum;
    *dirID = pb.dirInfo.ioDrDirID;
    return 1;
}

/* Looks for `name` in one folder given as a shell path. */
static int InFolder(const char *dirPath, const Str255 name, FSSpec *out) {
    short vref;
    long  dirID;
    if (!FolderID(dirPath, &vref, &dirID)) return 0;
    return FSMakeFSSpec(vref, dirID, name, out) == noErr;
}

/* Walks one folder looking for an application with a given creator.
 * This is what a PATH-scoped search has to do instead of asking the
 * Desktop Database, which knows about whole volumes and would happily
 * reach outside PATH. */
static int CreatorInFolder(short vref, long dirID, OSType creator,
                           FSSpec *out) {
    short i;
    for (i = 1; i < 2000; i++) {          /* a bound, not an expectation */
        CInfoPBRec pb;
        Str255 nm;
        memset(&pb, 0, sizeof(pb));
        pb.hFileInfo.ioNamePtr   = nm;
        pb.hFileInfo.ioVRefNum   = vref;
        pb.hFileInfo.ioDirID     = dirID;
        pb.hFileInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) break;      /* end of folder */
        if (pb.hFileInfo.ioFlAttrib & 0x10) continue;   /* a folder */
        if (pb.hFileInfo.ioFlFndrInfo.fdType == 'APPL' &&
            pb.hFileInfo.ioFlFndrInfo.fdCreator == creator)
            return FSMakeFSSpec(vref, dirID, nm, out) == noErr;
    }
    return 0;
}

/* HOW WIDE A SEARCH IS ALLOWED, from $SEARCHALL.
 *
 * The default is DELIBERATELY NARROW: $PATH and nothing else, even
 * when the thing being looked for is missing. A shell that quietly
 * rummages through the whole disk when a name is not on PATH is doing
 * something the user did not ask for and cannot predict -- and on a
 * Macintosh, where the Desktop Database can name every application on
 * every mounted volume, "rummage" is not an exaggeration.
 *
 *   SEARCHALL=ALL   use everything: PATH, then the built-in folder
 *                   list, and the Desktop Database for creator lookups
 *   anything else   PATH only. "PATH" is the spelling macshellrc
 *                   writes, because naming the default makes it
 *                   discoverable, but unset behaves identically.
 */
static int SearchAll(void) {
    const char *v = var_get("SEARCHALL");
    return (v && strcmp(v, "ALL") == 0);
}

/* Calls `visit` for each $PATH entry until one answers. Both the
 * by-name and by-creator searches walk PATH the same way; splitting it
 * twice is how the two would come to disagree about the separator. */
static int WalkPath(int (*visit)(const char *dir, void *ctx), void *ctx) {
    const char *path = var_get("PATH");
    char entry[SH_PATH_MAX + 1];
    int n = 0;

    if (!path) return 0;
    for (;;) {
        if (*path == ';' || *path == '\0') {
            entry[n] = '\0';
            if (n > 0 && visit(entry, ctx)) return 1;
            n = 0;
            if (*path == '\0') break;
        } else if (n < SH_PATH_MAX) {
            entry[n++] = *path;
        }
        path++;
    }
    return 0;
}

typedef struct { const unsigned char *name; FSSpec *out; } NameCtx;

static int VisitForName(const char *dir, void *ctx) {
    NameCtx *c = (NameCtx *)ctx;
    return InFolder(dir, c->name, c->out);
}

typedef struct { OSType creator; FSSpec *out; } CreatorCtx;

static int VisitForCreator(const char *dir, void *ctx) {
    CreatorCtx *c = (CreatorCtx *)ctx;
    short vref;
    long  dirID;
    if (!FolderID(dir, &vref, &dirID)) return 0;
    return CreatorInFolder(vref, dirID, c->creator, c->out);
}

/* $PATH first, because that is the setting the user controls.
 *
 * ENTRIES ARE SEPARATED BY ';', NOT ':'. This shell's paths already
 * give ':' a meaning -- HFS separates folders with ':' and permits '/'
 * inside a name, so the two are swapped on the way through, and
 * "/disk/a:b" names the file "a/b". A ':' between entries would be
 * ambiguous with a ':' inside one. macshellrc says the same thing to
 * whoever edits it. */
static int FindOnPath(const Str255 name, FSSpec *out) {
    NameCtx c;
    c.name = name;
    c.out  = out;
    return WalkPath(VisitForName, &c);
}

/* SENSIBLE FOLDERS, rather than giving up if the application is not
 * immediately beside this one. $PATH is consulted first; what follows
 * is the fallback for a shell whose macshellrc is missing, empty or
 * wrong, so that "nano" still works with no configuration at all.
 * The order is most-specific first: what the user is looking at, then
 * what shipped with us, then where the system keeps things. */
static int FindByName(const char *appName, FSSpec *out) {
    Str255 name;
    short  vref = 0, bootVref = 0;
    long   appDir = 0, parent = 0, dirID = 0;

    ToPascal(appName, name);

    /* 0. Wherever the user said to look. Under the default scope this
     * is the ONLY place tried -- see SearchAll(). */
    if (FindOnPath(name, out)) return 1;
    if (!SearchAll()) return 0;

    /* 1. The folder the shell is currently in. */
    {
        char cwd[SH_PATH_MAX + 1];
        FSSpec dirSpec;
        if (shfs_getcwd(cwd, sizeof(cwd)) == 0 && SpecFromPath(cwd, &dirSpec)) {
            CInfoPBRec pb;
            Str255 dn;
            memset(&pb, 0, sizeof(pb));
            pb.dirInfo.ioNamePtr   = dn;
            pb.dirInfo.ioVRefNum   = dirSpec.vRefNum;
            pb.dirInfo.ioDrDirID   = dirSpec.parID;
            pb.dirInfo.ioFDirIndex = -1;
            if (PBGetCatInfoSync(&pb) == noErr &&
                FSMakeFSSpec(dirSpec.vRefNum, dirSpec.parID, name, out) == noErr)
                return 1;
        }
    }

    /* 2. Beside this application, and 3. one folder out -- the builds
     * live in :68k: and :PPC: subfolders, so a sibling of that folder
     * is a thoroughly plausible place for the editor to have been
     * dragged to. */
    if (AppFolder(&vref, &appDir)) {
        if (FSMakeFSSpec(vref, appDir, name, out) == noErr) return 1;
        if (ParentOf(vref, appDir, &parent) &&
            FSMakeFSSpec(vref, parent, name, out) == noErr) return 1;
    }

    /* 4-6. The boot volume: its root, then the two folders Apple ships
     * applications in. */
    {
        long sysDir = 0;
        if (FindFolder(kOnSystemDisk, kSystemFolderType, kDontCreateFolder,
                       &bootVref, &sysDir) != noErr)
            bootVref = vref;                 /* fall back to ours */
    }
    if (bootVref != 0) {
        if (FSMakeFSSpec(bootVref, ROOT_DIR_ID, name, out) == noErr) return 1;
        if (NamedFolder(bootVref, "Applications", &dirID) &&
            FSMakeFSSpec(bootVref, dirID, name, out) == noErr) return 1;
        if (NamedFolder(bootVref, "Apple Extras", &dirID) &&
            FSMakeFSSpec(bootVref, dirID, name, out) == noErr) return 1;
    }

    return 0;
}

/* The Desktop Database: the same lookup the Finder performs when a
 * document is double-clicked. It knows where every application on a
 * volume is, so this finds SimpleText wherever the user keeps it --
 * which is exactly what searching folders by hand cannot promise.
 *
 * Every mounted volume is tried, because the editor is as likely to be
 * on the boot disk as on the one the user is working from. */
static int FindByCreator(unsigned long creator, FSSpec *out) {
    short i;

    /* Under the default scope the Desktop Database is exactly the
     * wrong tool: it names applications anywhere on any mounted
     * volume, which is the rummaging $SEARCHALL exists to prevent. So
     * PATH is walked and each folder examined instead -- slower, and
     * bounded by what the user asked for. */
    {
        CreatorCtx c;
        c.creator = (OSType)creator;
        c.out     = out;
        if (WalkPath(VisitForCreator, &c)) return 1;
    }
    if (!SearchAll()) return 0;

    for (i = 1; ; i++) {
        HParamBlockRec vp;
        DTPBRec        dt;
        Str255         vname, appName;
        short          vref;

        memset(&vp, 0, sizeof(vp));
        vp.volumeParam.ioNamePtr  = vname;
        vp.volumeParam.ioVolIndex = i;
        if (PBHGetVInfoSync(&vp) != noErr) break;        /* no more volumes */
        vref = vp.volumeParam.ioVRefNum;

        memset(&dt, 0, sizeof(dt));
        dt.ioNamePtr = 0;
        dt.ioVRefNum = vref;
        if (PBDTGetPath(&dt) != noErr) continue;         /* no desktop DB */

        dt.ioNamePtr     = appName;
        dt.ioFileCreator = (OSType)creator;
        dt.ioIndex       = 0;
        if (PBDTGetAPPLSync(&dt) != noErr) continue;

        if (FSMakeFSSpec(vref, dt.ioAPPLParID, appName, out) == noErr)
            return 1;
    }
    return 0;
}

/* ---- Finder information -------------------------------------------- */

static int FinderInfo(const char *path, FInfo *out) {
    FSSpec spec;
    if (!mac_has_fsspec()) {                /* System 6: by full path */
        Str255 hfs;
        if (!path || !*path || shfs_hfs_path(path, hfs) != 0) return 0;
        return HGetFInfo(0, 0, hfs, out) == noErr;
    }
    if (!SpecFromPath(path, &spec)) return 0;
    return FSpGetFInfo(&spec, out) == noErr;
}

int shl_is_app(const char *path) {
    FInfo fi;
    if (!FinderInfo(path, &fi)) return 0;
    return fi.fdType == 'APPL';
}

int shl_doc_creator(const char *docPath, unsigned long *creator) {
    FInfo fi;
    if (!creator || !FinderInfo(docPath, &fi)) return 1;
    *creator = (unsigned long)fi.fdCreator;
    return 0;
}

/* ---- the launch ----------------------------------------------------- */

/* Tells an already-running application to open a document, the way the
 * Finder does. Sent AFTER the launch rather than packed into the
 * launch parameters: building an AppParameters block by hand is a
 * quantity of Apple Event machinery that could not be tested from
 * here, whereas this is the ordinary path every Macintosh application
 * already implements. */
/* Builds an 'odoc' carrying one document.
 *
 * `target` may be a null descriptor when the event is going to be
 * handed to LaunchApplication rather than sent anywhere -- nothing
 * reads the target in that case. */
static OSErr BuildOpenDoc(const AEDesc *target, FSSpec *doc, AppleEvent *outAE) {
    AppleEvent ae;
    AEDesc     list, item;
    OSErr      e;

    e = AECreateAppleEvent(kCoreEventClass, kAEOpenDocuments, target,
                           kAutoGenerateReturnID, kAnyTransactionID, &ae);
    if (e != noErr) return e;

    if ((e = AECreateList(0L, 0, false, &list)) == noErr) {
        if ((e = AECreateDesc(typeFSS, (Ptr)doc, sizeof(*doc), &item)) == noErr) {
            e = AEPutDesc(&list, 0, &item);
            AEDisposeDesc(&item);
        }
        if (e == noErr) e = AEPutParamDesc(&ae, keyDirectObject, &list);
        AEDisposeDesc(&list);
    }

    if (e != noErr) { AEDisposeDesc(&ae); return e; }
    *outAE = ae;
    return noErr;
}

/* Sends an already-built event to a running process. */
static OSErr SendOpenDocTo(ProcessSerialNumber *psn, FSSpec *doc) {
    AppleEvent ae, reply;
    AEDesc     target;
    OSErr      e;

    e = AECreateDesc(typeProcessSerialNumber, (Ptr)psn, sizeof(*psn), &target);
    if (e != noErr) return e;
    e = BuildOpenDoc(&target, doc, &ae);
    AEDisposeDesc(&target);
    if (e != noErr) return e;

    e = AESend(&ae, &reply, kAENoReply, kAENormalPriority,
               kAEDefaultTimeout, 0L, 0L);
    AEDisposeDesc(&ae);
    return e;
}

static int LaunchSpec(FSSpec *app, const char *docPath,
                      char *err, int errCap) {
    LaunchParamBlockRec lp;
    AppleEvent ae;
    AEDesc     params;
    FSSpec     doc;
    int haveDoc = 0, haveAE = 0, haveParams = 0;
    OSErr e;

    memset(&lp, 0, sizeof(lp));
    lp.launchBlockID      = extendedBlock;
    lp.launchEPBLength    = extendedBlockLen;
    /* launchContinue keeps THIS application running, which is the
     * whole point -- without it the shell would be replaced by the
     * program it started and the user would have nothing to return
     * to. launchNoFileFlags concerns the Finder file-flags field, not
     * the parameters below. */
    lp.launchControlFlags = launchContinue | launchNoFileFlags;
    lp.launchAppSpec      = app;

    /* THE DOCUMENT GOES IN WITH THE LAUNCH, not in an event sent
     * afterwards.
     *
     * Sending 'odoc' once LaunchApplication had returned was a race
     * this could not win: the application has been started but has not
     * yet run a line of its own code, so it has installed no Apple
     * Event handlers and there is nothing there to accept the file.
     * Handing the same event to the Process Manager as launch
     * parameters is what the Finder does when you drop a document on
     * an icon, and it is delivered when the application is ready for
     * it. AECoerceDesc to typeAppParameters is the documented way to
     * turn one into the other. */
    if (docPath && *docPath) {
        if (!SpecFromPath(docPath, &doc)) {
            Copy(err, errCap, "no such file to open");
            return 1;
        }
        haveDoc = 1;
        {
            AEDesc nullTarget;
            nullTarget.descriptorType = typeNull;
            nullTarget.dataHandle     = NULL;
            if (BuildOpenDoc(&nullTarget, &doc, &ae) == noErr) {
                haveAE = 1;
                if (AECoerceDesc(&ae, typeAppParameters, &params) == noErr) {
                    haveParams = 1;
                    /* Locked because the Process Manager is handed a
                     * bare pointer into this handle and the launch may
                     * move memory. */
                    HLock((Handle)params.dataHandle);
                    lp.launchAppParameters =
                        (AppParametersPtr)*params.dataHandle;
                }
            }
        }
    }

    e = LaunchApplication(&lp);

    if (haveParams) { HUnlock((Handle)params.dataHandle); AEDisposeDesc(&params); }
    if (haveAE)     AEDisposeDesc(&ae);

    if (e != noErr) {
        char msg[64];
        sprintf(msg, "could not launch (error %d)", (int)e);
        Copy(err, errCap, msg);
        return 1;
    }

    /* Only if the document could not be packed into the launch. The
     * application is running by now, so an event stands a chance --
     * and saying nothing would be worse than trying. */
    if (haveDoc && !haveParams) {
        if (SendOpenDocTo(&lp.launchProcessSN, &doc) != noErr) {
            /* It IS running, so this is a partial success and says so:
             * reporting plain failure would send the user looking for a
             * window that is already open and empty. */
            Copy(err, errCap, "started, but would not accept the file");
            return 1;
        }
    }
    return 0;
}

/* ---- the public entry points ---------------------------------------- */

/* LaunchApplication is System 7. Say so plainly rather than calling an
 * unimplemented trap on a System 6 machine, which the 68k build
 * otherwise supports. */
static int HaveLaunch(char *err, int errCap) {
    /* gestaltOSAttr alone is not enough: System 6.0.x answers it too. */
    if (mac_has_procmgr() && mac_has_fsspec()) return 1;
    Copy(err, errCap, "launching needs System 7 or later");
    return 0;
}

int shl_launch(const char *appName, const char *docPath,
               char *err, int errCap) {
    FSSpec app;
    if (!appName) { Copy(err, errCap, "no application named"); return 1; }
    if (!HaveLaunch(err, errCap)) return 1;
    if (!FindByName(appName, &app)) {
        /* Say WHICH scope came up empty. "not found" is unhelpful when
         * the reason is that the search was deliberately narrow and the
         * user has forgotten they narrowed it. */
        Copy(err, errCap, SearchAll()
             ? "not found in any of the usual folders"
             : "not found on $PATH (set SEARCHALL=ALL to look wider)");
        return 1;
    }
    return LaunchSpec(&app, docPath, err, errCap);
}

int shl_launch_creator(unsigned long creator, const char *docPath,
                       char *err, int errCap) {
    FSSpec app;
    if (!HaveLaunch(err, errCap)) return 1;
    if (!FindByCreator(creator, &app)) {
        Copy(err, errCap, SearchAll()
             ? "not installed on any mounted disk"
             : "not on $PATH (set SEARCHALL=ALL to look wider)");
        return 1;
    }
    return LaunchSpec(&app, docPath, err, errCap);
}

int shl_launch_path(const char *appPath, const char *docPath,
                    char *err, int errCap) {
    FSSpec app;
    if (!HaveLaunch(err, errCap)) return 1;
    if (!SpecFromPath(appPath, &app)) {
        Copy(err, errCap, "no such file");
        return 1;
    }
    return LaunchSpec(&app, docPath, err, errCap);
}

/* The settings file is named by FULL PATH, not "nano.ini".
 *
 * config_select() hands a relative name to plain stdio, which resolves
 * it against the File Manager's default directory -- and the shell
 * moves that around as the user changes folders. By the time someone
 * types "nano", a bare name would write the handoff into whatever
 * folder they happened to be looking at, where nano will never find it.
 * The application folder is where nano lives, since the shell launches
 * the copy sitting beside itself. */
int shl_handoff(const char *docPath) {
    char   dir[SH_PATH_MAX + 1];
    char   shellPath[SH_PATH_MAX + 1];
    char   hfsPath[SH_PATH_MAX + 2];
    /* NOT named `pascal`: that is a calling-convention keyword in the
     * Mac headers and the compiler expands it to an __attribute__. */
    Str255 pstr;

    strcpy(hfsPath, NANO_CONFIG);           /* the fallback */

    /* config.c opens with plain fopen, so it needs an HFS path --
     * "Macintosh HD:68k:nano.ini" -- and not the shell's own
     * "/Macintosh HD/68k/nano.ini". Converting through shfs_hfs_path
     * keeps the separator swap in one place. */
    if (shfs_app_folder(dir, sizeof(dir)) == 0) {
        sprintf(shellPath, "%s/%s", dir, NANO_CONFIG);
        if (shfs_hfs_path(shellPath, pstr) == 0) {
            memcpy(hfsPath, pstr + 1, (size_t)pstr[0]);
            hfsPath[pstr[0]] = '\0';
        }
    }

    config_select(hfsPath);
    return config_set(HANDOFF_KEY, (docPath && *docPath) ? docPath : "");
}
