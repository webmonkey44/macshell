/*
 * config.h -- nano's build configuration for Classic Mac OS.
 *
 * nano is autoconf-based, and autoconf cannot run against a Retro68
 * cross-compiler in any useful way: its probes compile and RUN test
 * programs. This file is what those probes would have concluded,
 * written out by hand and justified.
 *
 * Original to this project. It contains no nano source.
 *
 * THE SHAPE OF IT: start from ENABLE_TINY, which is nano's own
 * minimal build, then switch on only what the layers underneath can
 * actually support. Starting minimal and adding is far easier to
 * debug than starting complete and removing.
 */
#pragma once

#define PACKAGE         "nano"
#define PACKAGE_NAME    "GNU nano"
#define PACKAGE_STRING  "GNU nano (bsd2mac port)"
#define VERSION         "bsd2mac"
#define PACKAGE_VERSION VERSION

/* ---- features OFF, each for a stated reason --------------------- */

#define ENABLE_TINY 1        /* nano's own minimal build */

/* No second process exists, so anything that runs a command goes.
 * These are compiled out rather than stubbed: a stub would leave the
 * menu item present and silently inert. */
#undef ENABLE_SPELLER
#undef ENABLE_FORMATTER
#undef ENABLE_LINTER
#undef HAVE_FORK
#undef HAVE_WAITPID

/* The file browser is the most POSIX-dependent part -- select(),
 * lstat(), symlink(). Off for the first build; a candidate to revisit
 * once the editor itself runs. */
#undef ENABLE_BROWSER
#undef ENABLE_OPERATINGDIR

/* Syntax highlighting leans on richer regexes than the BRE matcher
 * behind our regexec provides, and there is no colour on a Macintosh
 * Plus regardless. */
#undef ENABLE_COLOR
#undef ENABLE_NANORC

/* No locale, no gettext, no wide characters: Classic Mac OS uses
 * MacRoman and one script at a time. */
#undef ENABLE_NLS
#undef ENABLE_UTF8
#undef HAVE_WCHAR_H
#undef HAVE_NL_LANGINFO
#undef HAVE_LIBINTL_H

/* Off for a first build; none of it is load-bearing. */
#undef ENABLE_MOUSE
/* ENABLE_MULTIBUFFER also gates the `next`/`prev` links in
 * openfilestruct, and nano.c dereferences them outside any guard. The
 * struct is cheap; the FEATURE is what costs. Defining this keeps the
 * links and leaves the multi-buffer commands unreachable, which is a
 * smaller change than patching nano's source -- and this port should
 * modify nano as little as possible. */
#define ENABLE_MULTIBUFFER 1
#undef ENABLE_HISTORIES
/* ON, though filename completion is not the point. nano guards the
 * DEFINITION of free_chararray() with
 *     !ENABLE_TINY || ENABLE_TABCOMP || ENABLE_BROWSER
 * while text.c CALLS it unguarded -- an inconsistency in nano's own
 * configuration, not in this port. Enabling the cheapest of the three
 * guards is a smaller change than patching nano. */
#define ENABLE_TABCOMP 1
#undef ENABLE_WORDCOMPLETION
#undef ENABLE_LIBMAGIC
#undef HAVE_LIBMAGIC

/* ---- features ON ------------------------------------------------ */

#define ENABLE_HELP        1   /* text only; costs nothing */
#define ENABLE_JUSTIFY     1
#define ENABLE_WRAPPING    1
#define ENABLE_LINENUMBERS 1
#define ENABLE_COMMENT     1
#define ENABLE_EXTRA       1

/* ---- what the compat layer provides ----------------------------- */

#define HAVE_CONFIG_H  1
#define HAVE_GETEUID   1     /* nanocompat: fixed identity */
#define HAVE_REGEX_H   1     /* nanocompat: over the BRE matcher */
#define HAVE_ISATTY    1     /* nanocompat: the window is the terminal */
#define HAVE_SIGACTION 1     /* nanocompat: accepted, no effect */

/* ---- what genuinely is not there -------------------------------- */

#undef HAVE_FCHMOD       /* HFS has no permission bits this port honours */
#undef HAVE_FCHOWN
#undef HAVE_FSYNC        /* FlushVol exists but nothing here needs it */
#undef HAVE_FLOCKFILE    /* single-threaded */
#undef HAVE_FUNLOCKFILE
#undef HAVE_MMAP
#undef HAVE_SNPRINTF     /* Retro68 has it; left off until confirmed */
#undef HAVE_KEY_DEFINED  /* our curses subset has no define_key */
#undef HAVE_DEFINE_KEY

/* nano's own alias for the regex flag. Our regexec accepts it and
 * ignores it -- see nanocompat.h for what that costs. */
#define NANO_REG_EXTENDED 0
