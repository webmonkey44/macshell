/*
 * fastfetch.c -- a fastfetch-style system summary.
 *
 * Reports what Classic Mac OS can genuinely answer for, and nothing
 * more. Real fastfetch shows a long list of fields; several of them
 * have no meaning here and are omitted rather than filled with
 * plausible-looking noise:
 *
 *   Packages     there is no package manager on Mac OS 7/8/9
 *   Kernel       there is no kernel in the Unix sense; the nearest
 *                honest equivalent is the System and ROM version, and
 *                that is what is shown, under those names
 *   Terminal     the app IS the terminal, so it is reported as the
 *                frontend rather than invented
 *   Locale       the Script Manager models this quite differently from
 *                a POSIX locale, so it is left out
 *
 * Everything shown comes from Gestalt, the Memory Manager, QuickDraw's
 * globals or the File Manager. The host build fills the same fields
 * from the host so the layout can be exercised off-Mac.
 *
 * MEMORY: one static SysInfo, filled in place. No allocation.
 */

#include "shell.h"
#include "shellfs.h"
#include "shcolor.h"
#include "machinedb.h"
#include "procfs.h"
#include <string.h>
#include <stdio.h>

#ifdef MAC_PORT
#include <MacTypes.h>
#include <Gestalt.h>
#include "mactrap.h"
#include <MacMemory.h>
#include <Quickdraw.h>
#include <Files.h>
#include <Events.h>
#endif

#define FF_STR 64

typedef struct {
    char os[FF_STR];
    char host[FF_STR];
    char system[FF_STR];      /* "Kernel" has no meaning; this is honest */
    char rom[FF_STR];
    char model[FF_STR];   /* CPU, clock and year, from macmodels.json */
    char uptime[FF_STR];
    char shell[FF_STR];
    char display[FF_STR];
    char wm[FF_STR];
    char cpu[FF_STR];
    char fpu[FF_STR];
    char memory[FF_STR];
    char vm[FF_STR];
    char disk[FF_STR];
    char gpu[FF_STR];
    char sound[FF_STR];
} SysInfo;

/* ------------------------------------------------------------------ */
#ifdef MAC_PORT

static void mac_machine(char *out, int cap) {
    long v = 0;
    /* gestaltUserVisibleMachineName hands back a Pascal string with the
     * marketing name ("Macintosh IIci"), which is exactly the "Host"
     * field fastfetch wants. Older systems lack the selector, so fall
     * back to the numeric machine type. */
    /* gestaltUserVisibleMachineName is a late selector; mac_gestalt
     * returns 0 both when Gestalt is absent and when the selector is
     * unknown, so one test covers both. */
    if (mac_gestalt(gestaltUserVisibleMachineName, &v) && v) {
        StringPtr p = (StringPtr)v;
        int n = p[0];
        if (n > cap - 1) n = cap - 1;
        memcpy(out, p + 1, (size_t)n);
        out[n] = '\0';
        return;
    }
    if (mac_gestalt(gestaltMachineType, &v))
        snprintf(out, (size_t)cap, "Macintosh (type %ld)", v);
    else
        strncpy(out, "Macintosh (68000)", (size_t)cap);
    out[cap - 1] = '\0';
}

static void fill(SysInfo *s) {
    long v = 0;

    if (mac_gestalt(gestaltSystemVersion, &v))
        snprintf(s->os, FF_STR, "Mac OS %ld.%ld.%ld",
                 (v >> 8) & 0xF, (v >> 4) & 0xF, v & 0xF);
    else strcpy(s->os, "Mac OS");
    snprintf(s->system, FF_STR, "System %s", s->os + 7);

    {
        /* gestaltUserVisibleMachineName gives a name; the database adds
         * the CPU, clock and year, and covers machines whose ROM does
         * not carry a visible name at all. */
        MacModel mm;
        long mt = 0;
        s->model[0] = '\0';
        if (mac_gestalt(gestaltMachineType, &mt) && machinedb_model(mt, &mm)) {
            strncpy(s->host, mm.name, FF_STR);
            s->host[FF_STR-1] = '\0';
            if (mm.mhz)
                snprintf(s->model, FF_STR, "%s @ %d MHz%s%s",
                         mm.cpu[0] ? mm.cpu : "", mm.mhz,
                         mm.year ? ", " : "", mm.year ? "" : "");
            if (mm.year) {
                char y[16];
                sprintf(y, "%d", mm.year);
                strncat(s->model, y, FF_STR - strlen(s->model) - 1);
            }
            if (mm.cpu[0] && !s->cpu[0]) {
                strncpy(s->cpu, mm.cpu, FF_STR);
                s->cpu[FF_STR-1] = '\0';
            }
        } else {
            mac_machine(s->host, FF_STR);
        }
    }

    {
        /* gestaltROMVersion is the ROM's own revision word; the high
         * byte is the major version and the low byte the revision, so
         * $077D reads as 7.7D. Printing the raw word alone -- as this
         * did -- tells you almost nothing, and gestaltROMSize is a
         * different fact again, which is why the two are shown
         * separately. */
        long size = 0;
        if (mac_gestalt(gestaltROMVersion, &v)) {
            snprintf(s->rom, FF_STR, "%ld.%ld ($%04lX)",
                     (v >> 8) & 0xFF, v & 0xFF, v & 0xFFFF);
        } else strcpy(s->rom, "unknown");
        if (mac_gestalt(gestaltROMSize, &size) && size > 0) {
            char sz[24];
            snprintf(sz, sizeof(sz), ", %ldK", size / 1024);
            strncat(s->rom, sz, FF_STR - strlen(s->rom) - 1);
        }
    }

    {
        unsigned long secs = TickCount() / 60;
        snprintf(s->uptime, FF_STR, "%lu hour%s, %lu min%s",
                 secs / 3600, (secs / 3600) == 1 ? "" : "s",
                 (secs / 60) % 60, ((secs / 60) % 60) == 1 ? "" : "s");
    }

    strcpy(s->shell, "macshell");

    {   /* QuickDraw's globals carry the main screen; depth needs Color
         * QuickDraw, which a 68000 machine will not have. */
        int w = qd.screenBits.bounds.right - qd.screenBits.bounds.left;
        int h = qd.screenBits.bounds.bottom - qd.screenBits.bounds.top;
        long depth = 1;
        /* GetMainDevice is a Color QuickDraw call; on a 68000 Mac
         * there are no graphics devices and touching it is fatal.
         * mac_has_color_qd() answers safely even when Gestalt itself
         * is missing. */
        if (mac_has_color_qd()) {
            GDHandle gd = GetMainDevice();
            if (gd) depth = (**(**gd).gdPMap).pixelSize;
        }
        snprintf(s->display, FF_STR, "%dx%d @ %ld-bit", w, h, depth);
    }

    strcpy(s->wm, "Finder");

    {
        /* ONE namer, in mactrap.c, built from Gestalt.h's own constants.
         *
         * There used to be a table here and another in procfs.c, and
         * both were wrong -- differently. On a 7600 they reported a
         * 7400 and a 750 respectively, when Gestalt had plainly said
         * 0x0109, which the header calls gestaltCPU604e.
         *
         * macmodels.json is still consulted FIRST, because it is the
         * editable one and a machine this predates should be
         * addable without a rebuild. Its ids were shifted the same way
         * and have been corrected. */
        if (mac_gestalt(gestaltNativeCPUtype, &v)) {
            if (!machinedb_cpu(v, s->cpu, FF_STR))
                mac_cpu_name(v, s->cpu, FF_STR);
        } else {
            strcpy(s->cpu, "unknown");
        }
    }

    {
        const char *n = "none";
        if (mac_gestalt(gestaltFPUType, &v)) {
            switch (v) {
                case 1: n = "MC68881"; break;
                case 2: n = "MC68882"; break;
                case 3: n = "MC68040 built-in"; break;
                default: n = "none"; break;
            }
        }
        /* gestaltFPUType only knows the 68k coprocessors. Every
         * PowerPC a Mac shipped with has its FPU on the chip. */
        if (mac_gestalt(gestaltNativeCPUtype, &v) && v >= 0x100)
            n = "PowerPC built-in";
        strncpy(s->fpu, n, FF_STR); s->fpu[FF_STR-1] = '\0';
    }

    {   /* Physical RAM, and how much of OUR partition is left. The
         * free figure counts heap room not yet expanded into; FreeMem()
         * alone reads near zero in a program that never called
         * MaxApplZone(). */
        long phys = 0;
        ShMemStat m;
        if (!mac_gestalt(gestaltPhysicalRAMSize, &phys)) phys = 0;
        procfs_memstat(&m);
        if (m.partK > 0)
            snprintf(s->memory, FF_STR, "%ldK of %ldK free in app / %ldM physical",
                     m.appFreeK, m.partK, phys / (1024 * 1024));
        else
            snprintf(s->memory, FF_STR, "%ldK free in app / %ldM physical",
                     m.appFreeK, phys / (1024 * 1024));
    }

    if (mac_gestalt(gestaltVMAttr, &v) && (v & 1))
        strcpy(s->vm, "on");
    else
        strcpy(s->vm, "off");

    {   /* Boot volume free space, via the File Manager. */
        HParamBlockRec pb;
        Str255 name;
        memset(&pb, 0, sizeof(pb));
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = 1;
        if (PBHGetVInfoSync(&pb) == noErr) {
            long freeK = ((long)pb.volumeParam.ioVFrBlk *
                          (long)pb.volumeParam.ioVAlBlkSiz) / 1024;
            long totK  = ((long)pb.volumeParam.ioVNmAlBlks *
                          (long)pb.volumeParam.ioVAlBlkSiz) / 1024;
            snprintf(s->disk, FF_STR, "%ldM free of %ldM",
                     freeK / 1024, totK / 1024);
        } else strcpy(s->disk, "unknown");
    }

    if (mac_gestalt(gestaltQuickdrawVersion, &v))
        snprintf(s->gpu, FF_STR, "QuickDraw %s",
                 v >= 0x0200 ? "32-bit Color" : (v >= 0x0100 ? "Color" : "original"));
    else
        /* No Gestalt means an early System, which means the original
         * black-and-white QuickDraw. That is a fact, not a guess. */
        strcpy(s->gpu, "QuickDraw (original)");

    if (mac_gestalt(gestaltSoundAttr, &v))
        strcpy(s->sound, (v & (1L << 3)) ? "Sound Manager 3" : "Sound Manager");
    else strcpy(s->sound, "unknown");
}

/* ------------------------------------------------------------------ */
#else   /* host build, so the layout can be exercised off-Mac */

#include <time.h>

static void fill(SysInfo *s) {
    strcpy(s->os,      "host");
    strcpy(s->host,    "development machine");
    strcpy(s->system,  "n/a");
    strcpy(s->rom,     "n/a");
    strcpy(s->model,   "");
    {
        unsigned long secs = (unsigned long)(clock() / CLOCKS_PER_SEC);
        snprintf(s->uptime, FF_STR, "%lu hour%s, %lu min%s",
                 secs / 3600, (secs / 3600) == 1 ? "" : "s",
                 (secs / 60) % 60, ((secs / 60) % 60) == 1 ? "" : "s");
    }
    strcpy(s->shell,   "macshell");
    strcpy(s->display, "n/a");
    strcpy(s->wm,      "n/a");
    strcpy(s->cpu,     "host CPU");
    strcpy(s->fpu,     "built-in");
    strcpy(s->memory,  "n/a");
    strcpy(s->vm,      "n/a");
    strcpy(s->disk,    "n/a");
    strcpy(s->gpu,     "n/a");
    strcpy(s->sound,   "n/a");
}

#endif

/* ------------------------------------------------------------------ */
/* The logo. Six lines of the rainbow Apple, one stripe per line, which
 * is why the colours run green-yellow-orange-red-magenta-blue. On a
 * machine with no Color QuickDraw the escapes are stripped and it
 * still reads as an apple. */
static const struct { int sgr; const char *art; } kLogo[] = {
    { SHC_GREEN,   "       .:'   " },
    { SHC_GREEN,   "    _ :'_    " },
    { SHC_YELLOW,  " .'`_`-'_``. " },
    { SHC_YELLOW,  ":________.-' " },
    { SHC_RED,     ":_______:    " },
    { SHC_MAGENTA, " :_______`-; " },
    { SHC_BLUE,    "  `._.-._.'  " }
};
#define LOGO_LINES ((int)(sizeof(kLogo)/sizeof(kLogo[0])))
#define LOGO_W 14

int cmd_fastfetch(int argc, char **argv) {
    static SysInfo s;
    struct { const char *k; const char *v; } rows[16];
    int n = 0, i, lines;
    char title[FF_STR * 2];

    (void)argc; (void)argv;
    memset(&s, 0, sizeof(s));
    fill(&s);

    snprintf(title, sizeof(title), "%s@%s", s.shell, s.host);

    rows[n].k = "OS";       rows[n].v = s.os;      n++;
    rows[n].k = "Host";     rows[n].v = s.host;    n++;
    rows[n].k = "System";   rows[n].v = s.system;  n++;
    rows[n].k = "ROM";      rows[n].v = s.rom;     n++;
    rows[n].k = "Uptime";   rows[n].v = s.uptime;  n++;
    rows[n].k = "Shell";    rows[n].v = s.shell;   n++;
    rows[n].k = "Display";  rows[n].v = s.display; n++;
    rows[n].k = "WM";       rows[n].v = s.wm;      n++;
    rows[n].k = "CPU";      rows[n].v = s.cpu;     n++;
    rows[n].k = "FPU";      rows[n].v = s.fpu;     n++;
    rows[n].k = "GPU";      rows[n].v = s.gpu;     n++;
    rows[n].k = "Memory";   rows[n].v = s.memory;  n++;
    rows[n].k = "VM";       rows[n].v = s.vm;      n++;
    rows[n].k = "Disk";     rows[n].v = s.disk;    n++;
    rows[n].k = "Sound";    rows[n].v = s.sound;   n++;

    lines = (LOGO_LINES > n + 2) ? LOGO_LINES : n + 2;

    for (i = 0; i < lines; i++) {
        char line[256];
        const char *art = (i < LOGO_LINES) ? kLogo[i].art : "";
        int sgr = (i < LOGO_LINES) ? kLogo[i].sgr : SHC_RESET;
        int pad = LOGO_W - (int)strlen(art);
        if (pad < 1) pad = 1;

        line[0] = '\0';
        snprintf(line, sizeof(line), "%s%s%s%*s",
                 shc_seq(sgr), art, shc_seq(SHC_RESET), pad, "");

        if (i == 0) {
            sh_outf("%s%s%s%s\n", line, shc_seq(SHC_CYAN), title, shc_seq(SHC_RESET));
        } else if (i == 1) {
            char bar[FF_STR * 2];
            int k, w = (int)strlen(title);
            if (w > (int)sizeof(bar) - 1) w = (int)sizeof(bar) - 1;
            for (k = 0; k < w; k++) bar[k] = '-';
            bar[w] = '\0';
            sh_outf("%s%s\n", line, bar);
        } else if (i - 2 < n) {
            sh_outf("%s%s%-8s%s %s\n", line,
                    shc_seq(SHC_CYAN), rows[i - 2].k, shc_seq(SHC_RESET),
                    rows[i - 2].v);
        } else {
            sh_outf("%s\n", line);
        }
    }
    return 0;
}
