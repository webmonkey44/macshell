/*
 * procfs.c -- see procfs.h.
 *
 * The system figures come from two places:
 *
 *   MAC_PORT   Memory Manager (FreeMem, MaxBlock) and Gestalt
 *              (gestaltSystemVersion, gestaltNativeCPUtype), plus
 *              TickCount for uptime. These are the honest numbers for a
 *              Classic Mac.
 *   otherwise  the host's own values, so the shell can be exercised and
 *              tested on a development machine.
 *
 * Everything is rendered in the Linux format regardless, which is the
 * point: /proc/meminfo really does say "MemTotal:  N kB".
 */

#include "procfs.h"
#include "shproc.h"
#include "mactrap.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef MAC_PORT
/* Only the host build needs clock(); the Mac path uses TickCount().
 *
 * An earlier note here claimed Retro68's <time.h> needs other headers
 * first to define clock_t. That was wrong. The real cause, found much
 * later: <time.h> reaches <sys/_timespec.h>, which defines struct
 * timespec unconditionally -- so if something has already defined it,
 * the header aborts THERE and never reaches its clock_t typedef. The
 * "unknown type name clock_t" was fallout from a collision elsewhere,
 * not a property of <time.h>. Keeping the guard anyway, since the Mac
 * path genuinely has no use for it. */
#include <time.h>
#endif

#ifdef MAC_PORT
#include <MacTypes.h>
#include <MacMemory.h>
#include <Gestalt.h>
#include "mactrap.h"
#include <OSUtils.h>
#include <Events.h>
#endif

/* ---- the tree ---------------------------------------------------- */

static const char *kRootFiles[] = {
    "meminfo", "uptime", "loadavg", "cpuinfo", "version",
    "stat", "filesystems", "mounts", "self", "rom", NULL
};

/* "rom" is the System ROM itself -- the Toolbox as shipped, before any
 * extension patched a trap out of it.
 *
 * Like /proc/<pid>/mem it is real bytes rather than generated text, so
 * it is served through procfs_pread and never assembled into a buffer:
 * a ROM is 512K to 4MB. Unlike process memory, read-only is not a
 * decision anyone had to make -- it is read-only memory, and reading it
 * cannot disturb a running system. */
#define ROM_FILE "rom"

/* Is there a ROM to read? On a build or machine where there is not,
 * "rom" is HIDDEN rather than listed-and-unreadable: a file that `ls`
 * shows and `cat` then calls "No such file" is worse than one that was
 * never offered.
 *
 * This relies on ROM_FILE being LAST in kRootFiles, which is why it is
 * placed there -- hiding the final entry is just a shorter count, with
 * no index remapping to get wrong. */
static int rom_visible(void) { return mac_rom_size() > 0; }

static int root_file_count(void) {
    int n = 0;
    while (kRootFiles[n]) n++;
    if (!rom_visible()) n--;            /* drop the last entry */
    return n;
}
static const char *kPidFiles[] = {
    "cmdline", "comm", "stat", "status", "maps", "mem", "cwd", NULL
};

static int is_pid_dir(const char *s);       /* defined below */
long procfs_size(const char *path);         /* defined below */

/* "mem" is the application's whole memory partition, READ ONLY.
 *
 * It is the one file here that is not text generated on demand: it is
 * the live bytes, streamed straight out of the process at whatever
 * offset is asked for. That is why procfs_pread exists -- a partition
 * is measured in megabytes and there is no buffer to generate it into.
 *
 * There is deliberately no way to write it. Classic Mac OS has one flat
 * address space with no protection between applications, which is what
 * makes reading another process possible at all and what makes writing
 * unthinkable: a stray store would corrupt a running application or the
 * System with nothing to catch it.
 *
 * It is BINARY. `cat` will happily spray a megabyte of it at the
 * transcript; `dump` is the readable way to look at the same bytes. */
static int is_mem_file(const char *a, const char *b, long *pidOut) {
    if (!is_pid_dir(a) || strcmp(b, "mem") != 0) return 0;
    *pidOut = atol(a);
    return 1;
}

/* EVERY process gets a directory, not only this one.
 *
 * /proc used to hold a single entry for the shell, which was honest
 * while nothing could see further -- the Process Manager can, so it
 * now lists what is actually running. `maps` is the addition that
 * makes this useful for debugging: it reports where a process's
 * partition sits in memory and how much of it is left. */
static int find_proc(long pid, ShProcInfo *out) {
    ShProcIter it = SHPROC_ITER_INIT;
    while (shproc_next(&it, out))
        if (out->pid == pid) return 1;
    return 0;
}

/* Counts them, for the directory listing. */
static int proc_count(void) {
    ShProcIter it = SHPROC_ITER_INIT;
    ShProcInfo p;
    int n = 0;
    while (shproc_next(&it, &p)) n++;
    return n;
}

static int proc_at(int index, ShProcInfo *out) {
    ShProcIter it = SHPROC_ITER_INIT;
    int n = 0;
    while (shproc_next(&it, out))
        if (n++ == index) return 1;
    return 0;
}

long procfs_self_pid(void) { return 1; }   /* stable: one app, one "process" */

int procfs_is_proc(const char *path) {
    if (!path) return 0;
    if (strcmp(path, "/proc") == 0) return 1;
    return strncmp(path, "/proc/", 6) == 0;
}

/* Splits "/proc/<a>/<b>" into its two components. */
static void split_proc(const char *path, char *a, char *b) {
    const char *p = path + 5;            /* past "/proc" */
    int i = 0;
    a[0] = b[0] = '\0';
    if (*p == '/') p++;
    while (*p && *p != '/' && i < 63) a[i++] = *p++;
    a[i] = '\0';
    if (*p == '/') p++;
    i = 0;
    while (*p && *p != '/' && i < 63) b[i++] = *p++;
    b[i] = '\0';
}

static int is_pid_dir(const char *s) {
    int i;
    if (!s[0]) return 0;
    for (i = 0; s[i]; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

/* ---- system figures ---------------------------------------------- */

static long mem_total_kb(void) {
#ifdef MAC_PORT
    /* Gestalt rather than walking the application zone by hand.
     * Reaching into THz to subtract bkLim from the zone base needs
     * ApplicZone() to be correctly prototyped, and depends on the
     * layout of a structure the Memory Manager owns -- fragile for a
     * figure Gestalt reports directly. This is also closer to what
     * /proc/meminfo means by MemTotal: the machine's RAM. */
    long v = 0;
    if (mac_gestalt(gestaltLogicalRAMSize, &v) && v > 0)
        return v / 1024;
    if (mac_gestalt(gestaltPhysicalRAMSize, &v) && v > 0)
        return v / 1024;
    /* No Gestalt: a machine that old is a Plus or SE, so 4 MB is the
     * realistic ceiling and a better answer than a made-up figure. */
    return 4096;
#else
    return 262144;                        /* 256 MB, host stand-in */
#endif
}

/* The application heap starts small and grows on demand up to
 * ApplLimit, unless the program called MaxApplZone(). FreeMem() and
 * MaxBlock() only see the zone as it is now, so a console program that
 * never expanded its zone reads "0K free" with megabytes still to come.
 * The room left to grow into is counted here. */
static long app_grow_bytes(void) {
#ifdef MAC_PORT
    THz z = ApplicationZone();
    long g = (long)(GetApplLimit() - (Ptr)z->bkLim);
    return g > 0 ? g : 0;
#else
    return 0;
#endif
}

static long mem_free_kb(void) {
#ifdef MAC_PORT
    return (long)((FreeMem() + app_grow_bytes()) / 1024);
#else
    return 131072;
#endif
}

static long mem_largest_kb(void) {
#ifdef MAC_PORT
    /* MaxBlock is the largest block the zone holds now. A new block can
     * also take the unexpanded room at the top, so the larger of the
     * two is a safe lower bound. */
    long m = (long)MaxBlock(), g = app_grow_bytes();
    return (m > g ? m : g) / 1024;
#else
    return 98304;
#endif
}

/* Memory outside every partition: what the Process Manager has left
 * for new programs and temporary memory. This is the "Largest Unused
 * Block" of About This Computer. -1 where there is no temporary memory
 * (System 6 without MultiFinder). */
static int has_temp_mem(void) {
#ifdef MAC_PORT
    long v = 0;
    return mac_gestalt(gestaltOSAttr, &v) && (v & (1L << gestaltTempMemSupport));
#else
    return 1;
#endif
}

static long sys_free_kb(void) {
#ifdef MAC_PORT
    if (!has_temp_mem()) return -1;
    return (long)(TempFreeMem() / 1024);
#else
    return 131072;
#endif
}

static long sys_largest_kb(void) {
#ifdef MAC_PORT
    Size grow = 0;
    if (!has_temp_mem()) return -1;
    return (long)(TempMaxMem(&grow) / 1024);
#else
    return 98304;
#endif
}

static long app_partition_kb(void) {
    ShProcIter it = SHPROC_ITER_INIT;
    ShProcInfo p;
    while (shproc_next(&it, &p))
        if (p.isSelf) return p.sizeK;
    return -1;
}

void procfs_memstat(ShMemStat *m) {
    m->totalK      = mem_total_kb();
    m->sysFreeK    = sys_free_kb();
    m->sysLargestK = sys_largest_kb();
    m->partK       = app_partition_kb();
    m->appFreeK    = mem_free_kb();
    m->appLargestK = mem_largest_kb();
}

long procfs_app_free_kb(void) { return mem_free_kb(); }

static unsigned long uptime_secs(void) {
#ifdef MAC_PORT
    return (unsigned long)(TickCount() / 60);   /* 60.15 ticks/sec */
#else
    return (unsigned long)(clock() / CLOCKS_PER_SEC) + 1;
#endif
}

static void os_version(char *buf, int cap) {
#ifdef MAC_PORT
    long v = 0;
    if (mac_gestalt(gestaltSystemVersion, &v)) {
        snprintf(buf, (size_t)cap, "Mac OS %ld.%ld.%ld",
                 (v >> 8) & 0xF, (v >> 4) & 0xF, v & 0xF);
        return;
    }
    strncpy(buf, "Mac OS", (size_t)cap);
#else
    strncpy(buf, "host", (size_t)cap);
#endif
    buf[cap - 1] = '\0';
}

static void cpu_name(char *buf, int cap) {
#ifdef MAC_PORT
    /* THE SAME namer fastfetch uses, in mactrap.c.
     *
     * This had its own table and it disagreed with fastfetch's: both
     * read the same Gestalt value and named it differently, so
     * /proc/cpuinfo and `fastfetch` reported different processors on one
     * machine. Two tables for one fact is how that happens. */
    long t = 0;
    if (mac_gestalt(gestaltNativeCPUtype, &t)) {
        mac_cpu_name(t, buf, cap);
        return;
    }
#endif
    strncpy(buf, "generic", (size_t)cap);
    buf[cap - 1] = '\0';
}

/* ---- file generation --------------------------------------------- */

int procfs_read(const char *path, char *buf, int cap) {
    char a[64], b[64], tmp[64];
    int n = 0;

    if (!procfs_is_proc(path)) return -1;
    split_proc(path, a, b);
    buf[0] = '\0';

    if (!a[0]) return -1;                 /* "/proc" itself is a dir */

    if (!b[0]) {
        if (strcmp(a, "meminfo") == 0) {
            /* MemFree and MemAvailable are system-wide, as on Linux:
             * memory outside every partition, and the largest block a
             * new program could get. The App lines are this shell's own
             * partition. Without temporary memory the system figures
             * fall back to the partition's. */
            ShMemStat ms;
            procfs_memstat(&ms);
            n = snprintf(buf, (size_t)cap,
                "MemTotal:     %8ld kB\n"
                "MemFree:      %8ld kB\n"
                "MemAvailable: %8ld kB\n"
                "AppPartition: %8ld kB\n"
                "AppFree:      %8ld kB\n"
                "AppLargest:   %8ld kB\n",
                ms.totalK,
                ms.sysFreeK >= 0 ? ms.sysFreeK : ms.appFreeK,
                ms.sysLargestK >= 0 ? ms.sysLargestK : ms.appLargestK,
                ms.partK, ms.appFreeK, ms.appLargestK);
        } else if (strcmp(a, ROM_FILE) == 0) {
            /* Reached only by a caller that has not used procfs_pread;
             * hand back the first chunk rather than nothing. */
            n = mac_rom_read(0, buf, cap);
            if (n < 0) return -1;
        } else if (strcmp(a, "uptime") == 0) {
            unsigned long u = uptime_secs();
            n = snprintf(buf, (size_t)cap, "%lu.00 %lu.00\n", u, u);
        } else if (strcmp(a, "loadavg") == 0) {
            /* Classic Mac OS is cooperatively scheduled with no run
             * queue to sample, so the averages are reported as zero
             * rather than invented. The shape is Linux's. */
            n = snprintf(buf, (size_t)cap, "0.00 0.00 0.00 1/1 %ld\n",
                         procfs_self_pid());
        } else if (strcmp(a, "cpuinfo") == 0) {
            cpu_name(tmp, sizeof(tmp));
            n = snprintf(buf, (size_t)cap,
                "processor\t: 0\n"
                "vendor_id\t: Motorola/IBM\n"
                "model name\t: %s\n"
                "cpu MHz\t\t: unknown\n", tmp);
        } else if (strcmp(a, "version") == 0) {
            os_version(tmp, sizeof(tmp));
            n = snprintf(buf, (size_t)cap,
                "%s (macshell) #1\n", tmp);
        } else if (strcmp(a, "stat") == 0) {
            unsigned long u = uptime_secs();
            n = snprintf(buf, (size_t)cap,
                "cpu  %lu 0 0 0 0 0 0\n"
                "btime %lu\n"
                "processes 1\n", u * 60, (unsigned long)0);
        } else if (strcmp(a, "filesystems") == 0) {
            n = snprintf(buf, (size_t)cap, "\thfs\n");
        } else if (strcmp(a, "mounts") == 0) {
            n = snprintf(buf, (size_t)cap, "/ / hfs rw 0 0\n");
        } else if (strcmp(a, "self") == 0) {
            n = snprintf(buf, (size_t)cap, "%ld\n", procfs_self_pid());
        } else {
            return -1;
        }
        return n;
    }

    /* /proc/<pid>/... -- for ANY running process. */
    if (!is_pid_dir(a)) return -1;
    {
        ShProcInfo p;
        char arch[12];
        if (!find_proc(atol(a), &p)) return -1;
        if (shproc_arch(p.pid, arch, (int)sizeof(arch)) != 0) strcpy(arch, "?");

        if (strcmp(b, "cmdline") == 0)
            n = snprintf(buf, (size_t)cap, "%s%c", p.name, '\0');
        else if (strcmp(b, "comm") == 0)
            n = snprintf(buf, (size_t)cap, "%s\n", p.name);
        else if (strcmp(b, "cwd") == 0) {
            /* Only answerable for ourselves: the Process Manager does
             * not record another application's working directory, and
             * inventing one would be worse than declining. */
            char cwd[SH_PATH_MAX + 1];
            if (!p.isSelf) return -1;
            if (shfs_getcwd(cwd, sizeof(cwd)) != 0) strcpy(cwd, "/");
            n = snprintf(buf, (size_t)cap, "%s\n", cwd);
        } else if (strcmp(b, "stat") == 0)
            n = snprintf(buf, (size_t)cap, "%ld (%s) %c 0 %ld %ld\n",
                         p.pid, p.name, p.isSelf ? 'R' : 'S',
                         p.launcher, p.pid);
        else if (strcmp(b, "status") == 0)
            n = snprintf(buf, (size_t)cap,
                "Name:\t%s\n"
                "State:\t%s\n"
                "Pid:\t%ld\n"
                "PPid:\t%ld\n"
                "Creator:\t%s\n"
                "Code:\t%s\n"
                "Kind:\t%s\n"
                "VmSize:\t%8ld kB\n"
                "VmRSS:\t%8ld kB\n",
                p.name, p.isSelf ? "R (running)" : "S (sleeping)",
                p.pid, p.launcher, p.creator, arch,
                p.isBackground ? "background" : "application",
                p.sizeK, p.sizeK - p.freeK);
        else if (strcmp(b, "mem") == 0) {
            /* Reached only by a caller that has not used procfs_pread.
             * Hand back the first chunk rather than nothing, so such a
             * caller sees data instead of a mysterious failure. */
            char memWhy[64];
            n = shproc_read(p.pid, 0, buf, cap, memWhy, (int)sizeof(memWhy));
            if (n < 0) return -1;
        }
        else if (strcmp(b, "maps") == 0) {
            /* THE WHOLE LAYOUT, in three lines.
             *
             * A Classic Mac OS process is ONE contiguous partition
             * carved out of the System heap at launch, holding the
             * application heap, the A5 world and the stack together.
             * There is no virtual memory, no separate text and data
             * mappings at distinct addresses -- so base, size and free
             * describe it completely. A thirty-line /proc/<pid>/maps
             * here would be thirty lines of invention. */
            unsigned long base = p.base;
            unsigned long size = (unsigned long)p.sizeK * 1024UL;
            unsigned long used = (unsigned long)(p.sizeK - p.freeK) * 1024UL;
            n = snprintf(buf, (size_t)cap,
                "%08lx-%08lx rw-p partition  %s\n"
                "%08lx-%08lx rw-p in use     %ld kB\n"
                "%08lx-%08lx ---p free       %ld kB\n",
                base, base + size, p.name,
                base, base + used, p.sizeK - p.freeK,
                base + used, base + size, p.freeK);
        }
        else return -1;
    }

    return n;
}

/* ---- directory behaviour ----------------------------------------- */

int procfs_opendir(const char *path) {
    char a[64], b[64];
    if (!procfs_is_proc(path)) return 0;
    split_proc(path, a, b);
    if (!a[0]) return 1;                        /* /proc */
    if (!b[0] && is_pid_dir(a)) {               /* /proc/<pid> */
        ShProcInfo p;
        if (find_proc(atol(a), &p)) return 1;
    }
    return 0;                                   /* files are not dirs */
}

int procfs_readdir(const char *path, long index, ShDirEnt *e) {
    char a[64], b[64], pid[16];
    split_proc(path, a, b);
    memset(e, 0, sizeof(*e));

    if (!a[0]) {                                 /* listing /proc */
        int nf = root_file_count();
        if (index < nf) {
            char child[96];
            long sz;
            strncpy(e->name, kRootFiles[index], SH_NAME_MAX);
            e->isDir = 0;
            e->rsize = 0;
            /* Sized like the per-pid files, so `ls -l /proc` shows that
             * rom is megabytes rather than the zero a generated file
             * would report. */
            snprintf(child, sizeof(child), "/proc/%s", e->name);
            sz = procfs_size(child);
            e->size = (sz > 0) ? sz : 0;
            return 1;
        }
        if (index - nf < proc_count()) {          /* one dir per process */
            ShProcInfo p;
            if (!proc_at((int)(index - nf), &p)) return 0;
            sprintf(pid, "%ld", p.pid);
            strncpy(e->name, pid, SH_NAME_MAX);
            e->isDir = 1;
            return 1;
        }
        return 0;
    }

    if (is_pid_dir(a) && !b[0]) {                 /* listing /proc/<pid> */
        int nf = 0;
        while (kPidFiles[nf]) nf++;
        if (index < nf) {
            char child[160];
            long sz;
            strncpy(e->name, kPidFiles[index], SH_NAME_MAX);
            e->isDir = 0;
            /* Sized here, not left at zero.
             *
             * A listing used to report 0 for every synthetic file, which
             * was merely uninformative while they were all generated
             * text -- and would be misleading now that `mem` is a whole
             * memory partition. `ls -l /proc/<pid>` should show that it
             * is megabytes. */
            snprintf(child, sizeof(child), "/proc/%s/%s", a, e->name);
            sz = procfs_size(child);
            if (sz > 0) e->size = sz;
            return 1;
        }
        return 0;
    }
    return 0;
}

int procfs_stat(const char *path, ShDirEnt *e) {
    char a[64], b[64], buf[512];
    if (!procfs_is_proc(path)) return -1;
    split_proc(path, a, b);

    if (e) {
        memset(e, 0, sizeof(*e));
        strncpy(e->name, b[0] ? b : (a[0] ? a : "proc"), SH_NAME_MAX);
    }

    if (!a[0]) { if (e) e->isDir = 1; return 0; }             /* /proc */
    if (!b[0] && is_pid_dir(a)) {                              /* /proc/<pid> */
        ShProcInfo p;
        if (find_proc(atol(a), &p)) { if (e) e->isDir = 1; return 0; }
        return -1;
    }
    {   /* a file. procfs_size knows the difference between content
         * generated on demand -- whose size is however much it comes to
         * -- and /proc/<pid>/mem, whose size is the partition and must
         * not be found by generating it. */
        long n = procfs_size(path);
        (void)buf;
        if (n < 0) return -1;
        if (e) { e->isDir = 0; e->size = n; e->rsize = 0; }
        return 0;
    }
}

/* ---- offset-capable reading ---------------------------------------- */

long procfs_size(const char *path) {
    char a[64], b[64], buf[1024];
    long pid;
    int n;

    if (!procfs_is_proc(path)) return -1;
    split_proc(path, a, b);

    if (!b[0] && strcmp(a, ROM_FILE) == 0)
        return rom_visible() ? mac_rom_size() : -1;

    if (is_mem_file(a, b, &pid)) {
        /* The partition size, from the Process Manager. This is what
         * makes `ls -l /proc/<pid>/mem` report something real rather
         * than the zero a generated file would show. */
        ShProcInfo p;
        if (!find_proc(pid, &p)) return -1;
        return p.sizeK * 1024L;
    }

    n = procfs_read(path, buf, (int)sizeof(buf));
    return (n < 0) ? -1 : (long)n;
}

int procfs_pread(const char *path, unsigned long offset, char *buf, int cap) {
    char a[64], b[64];
    long pid;

    if (!procfs_is_proc(path) || !buf || cap <= 0) return -1;
    split_proc(path, a, b);

    /* The ROM, straight out of read-only memory. */
    if (!b[0] && strcmp(a, ROM_FILE) == 0) {
        int n = mac_rom_read(offset, buf, cap);
        return (n < 0) ? 0 : n;
    }

    /* The live bytes, straight out of the process. shproc_read confines
     * the range to the partition -- a check that is a safety
     * requirement rather than a courtesy, since an out-of-range read
     * here is a bus error and not something the shell could catch. */
    if (is_mem_file(a, b, &pid)) {
        char why[64];
        int n = shproc_read(pid, offset, buf, cap, why, (int)sizeof(why));
        /* Past the end reads as end-of-file rather than an error: that
         * is what a reader looping to EOF expects. */
        return (n < 0) ? 0 : n;
    }

    /* Everything else is small text generated on demand. Generating it
     * and slicing keeps ONE code path in the callers, at the cost of
     * regenerating for each chunk -- which for a few hundred bytes is
     * not worth avoiding. */
    {
        char whole[1024];
        int n = procfs_read(path, whole, (int)sizeof(whole));
        int avail;
        if (n < 0) return -1;
        if (offset >= (unsigned long)n) return 0;
        avail = n - (int)offset;
        if (avail > cap) avail = cap;
        memcpy(buf, whole + offset, (size_t)avail);
        return avail;
    }
}
