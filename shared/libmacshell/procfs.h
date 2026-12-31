/*
 * procfs.h -- a synthetic /proc, laid out the way Linux lays it out
 * but reporting figures that mean something on a Classic Mac.
 *
 * The point is that a script or a habit that works on Linux works
 * here: `cat /proc/meminfo` gives MemTotal/MemFree in kB,
 * `cat /proc/uptime` gives two floats, `cat /proc/loadavg` gives the
 * familiar five fields. What changes is where the numbers come from --
 * FreeMem()/MaxBlock() and Gestalt() rather than the Linux kernel.
 *
 * Entries deliberately provided (everything else returns ENOENT):
 *
 *   /proc/meminfo      MemTotal, MemFree, MemAvailable  (kB, like Linux)
 *   /proc/uptime       uptime and idle seconds, two decimals
 *   /proc/loadavg      1/5/15 minute, running/total, last pid
 *   /proc/cpuinfo      processor, vendor_id, model name, cpu MHz
 *   /proc/version      an OS version string in Linux's shape
 *   /proc/stat         cpu jiffies line, btime, processes
 *   /proc/filesystems  the mounted volume types
 *   /proc/mounts       one line per mounted volume
 *   /proc/self         symlink-ish alias for the shell's own pid
 *   /proc/<pid>/       cmdline, comm, stat, status, cwd
 *
 * MEMORY: every file is generated on demand into a caller-supplied
 * buffer. Nothing is cached and nothing is allocated -- on a machine
 * with a 512K partition a cached /proc tree would be absurd.
 */
#pragma once

#include "shellfs.h"

/* Is this path inside the synthetic tree? Accepts "/proc" and
 * "/proc/..." only, so a real file called "procmail" is untouched. */
int procfs_is_proc(const char *path);

/* Directory listing. procfs_opendir returns 1 if the path is a
 * directory in the tree. procfs_readdir fills `e` for entry `index`,
 * returning 1 while entries remain. */
int procfs_opendir(const char *path);
int procfs_readdir(const char *path, long index, ShDirEnt *e);

/* stat. `e` may be NULL when the caller only wants existence. */
int procfs_stat(const char *path, ShDirEnt *e);

/* Generates a file's contents into `buf`. Returns the number of bytes
 * written, or -1 if the path is not a readable /proc file. */
int procfs_read(const char *path, char *buf, int cap);

/* Reads at an OFFSET, so a synthetic file may be larger than any buffer
 * the caller is willing to spend.
 *
 * This exists for /proc/<pid>/mem, which is an application's whole
 * memory partition -- often megabytes, and never something to generate
 * into a buffer first. Everything else here is a few hundred bytes and
 * is served by generating it and slicing, so callers need only one
 * code path.
 *
 * Returns bytes copied, 0 at end of file, -1 if the path is not a
 * readable synthetic file. */
int procfs_pread(const char *path, unsigned long offset, char *buf, int cap);

/* The total size of a synthetic file, for `ls -l`. -1 if unknown. */
long procfs_size(const char *path);

/* The pid the shell reports for itself. Classic Mac OS has no real
 * pids, so this is a stable synthetic one. */
long procfs_self_pid(void);

/* Memory figures, in KB. sys* are outside every partition (-1 when the
 * system has no temporary memory); app* are this program's partition,
 * counting the heap room not yet expanded into. */
typedef struct {
    long totalK;        /* logical RAM: built-in plus virtual memory */
    long sysFreeK;      /* free outside all partitions */
    long sysLargestK;   /* largest block a new program could get */
    long partK;         /* this program's partition, -1 if unknown */
    long appFreeK;      /* free in this partition's heap */
    long appLargestK;   /* largest allocation possible in it */
} ShMemStat;

void procfs_memstat(ShMemStat *m);

/* Free memory in this program's heap, KB (see ShMemStat.appFreeK). */
long procfs_app_free_kb(void);

