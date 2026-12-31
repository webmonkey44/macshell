/*
 * signal.h -- shadowing Retro68's, which cascades on `pid_t`.
 *
 * Classic Mac OS has no signals. The calls are accepted and do
 * nothing, which is the right answer for a program that installs
 * handlers at startup: failing would make it conclude the system is
 * broken and refuse to run.
 */
#pragma once
#include "mactypes_compat.h"
#include "nanocompat.h"

/* Guarded: a toolchain that already has these must win. Defining
 * sigset_t unconditionally collides wherever a real one exists. */
#ifndef __sigset_t_defined
#ifndef _SIGSET_T_DECLARED
typedef unsigned long sigset_t;
#define _SIGSET_T_DECLARED
#endif
#endif

#ifndef __sig_atomic_t_defined
typedef int sig_atomic_t;
#define __sig_atomic_t_defined
#endif
