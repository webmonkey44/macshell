/*
 * boottrace.c -- see boottrace.h.
 *
 * File Manager calls only, no stdio: the trace has to work before the
 * C library and the console are up, and keep working if they are the
 * problem.
 */
#include "boottrace.h"
#include <string.h>
#include <stdio.h>

#ifdef MAC_PORT
#include <MacTypes.h>
#include <MacMemory.h>
#include <Files.h>
#include <Gestalt.h>
#include <Events.h>

static Str63 gFile;
static int gOn;

static void put(const char *s, int truncate)
{
	short ref;
	long n = (long)strlen(s);
	if (!gOn) return;
	if (HOpen(0, 0, gFile, fsRdWrPerm, &ref) != noErr) { gOn = 0; return; }
	if (truncate) SetEOF(ref, 0);
	SetFPos(ref, fsFromLEOF, 0);
	FSWrite(ref, &n, s);
	FSClose(ref);
	FlushVol(NULL, 0);
}

/* Heap room not yet expanded into: FreeMem() does not count it. */
static long grow_k(void)
{
	THz z = ApplicationZone();
	long g = (long)(GetApplLimit() - (Ptr)z->bkLim);
	return g > 0 ? g / 1024 : 0;
}

void bt_start(const char *name)
{
	char line[200];
	long sys = 0, cpu = 0, ram = 0, vm = 0;
	int len = (int)strlen(name);
	if (len > 31 - 12) len = 31 - 12;
	memcpy(gFile + 1, name, len);
	memcpy(gFile + 1 + len, " startup log", 12);
	gFile[0] = (unsigned char)(len + 12);

	gOn = 1;
	HCreate(0, 0, gFile, 'ttxt', 'TEXT');	/* fails harmlessly if it exists */
	Gestalt(gestaltSystemVersion, &sys);
	Gestalt(gestaltNativeCPUtype, &cpu);
	Gestalt(gestaltPhysicalRAMSize, &ram);
	Gestalt(gestaltVMAttr, &vm);
	sprintf(line, "%.*s startup log\r"
		"system %lx, cpu %lx, ram %ldK, vm %s\r"
		"ticks    free K  grow K  max K  stack K  step\r",
		len, name, sys, cpu, ram / 1024, (vm & 1) ? "on" : "off");
	put(line, 1);
	bt_mark("start");
}

void bt_mark(const char *step)
{
	char line[200];
	if (!gOn) return;
	sprintf(line, "%-8lu %6ld  %6ld  %5ld  %6ld   %.120s\r",
		(unsigned long)TickCount(), (long)FreeMem() / 1024, grow_k(),
		(long)MaxBlock() / 1024, (long)StackSpace() / 1024, step);
	put(line, 0);
}

#else

void bt_start(const char *name) { (void)name; }
void bt_mark(const char *step) { (void)step; }

#endif
