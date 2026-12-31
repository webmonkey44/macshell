/*
 * shell.h -- a Bourne-ish shell for Classic Mac OS, with the POSIX
 * utilities built in.
 *
 * The commands are compiled in rather than exec'd, because Classic Mac
 * OS has no fork/exec and no notion of a child process. That is the
 * one structural difference from a Linux shell; argument handling,
 * option parsing, globbing, redirection and exit statuses are all
 * meant to behave the way a Linux user expects.
 *
 * Line-driven, exactly like the games in this project, so it reuses
 * the same frontends: a scrolling transcript and a single input line,
 * on Mac (QuickDraw), X11 and Win32.
 *
 * MEMORY: the shell allocates nothing at run time. Argument vectors,
 * the glob buffer and the history ring are fixed-size statics sized
 * for a machine with a few hundred K to spare, and file operations
 * stream through one shared 512-byte buffer rather than slurping.
 */
#pragma once

#include "shellfs.h"

#define SH_MAX_ARGS     64
#define SH_MAX_LINE     1023   /* a typed or remote command line */
#define SH_SCRIPT_LINE  255    /* a line of a script; kept short, the
                                * script runner holds a few per nesting
                                * level on a small 68k stack */
#define SH_HISTORY      24     /* ring; oldest is overwritten */
#define SH_GLOB_MAX     32     /* expansions per pattern */

/* Output goes through these, which each frontend implements -- the
 * same arrangement the games use. */
void sh_out(const char *s);                 /* one line, newline implied */
void sh_outf(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* Mid-script input.
 *
 * The shell is line-driven: the frontend hands it one line at a time
 * and gets control back. A script that calls `read` therefore cannot
 * simply block on stdin -- in a GUI there is no stdin, and the event
 * loop is the caller.
 *
 * So each frontend supplies a reader. The console one is a plain
 * fgets. The GUI ones run a NESTED event loop that pumps redraws and
 * keystrokes until Return, then hands back the line -- which keeps the
 * window responsive without the script executor having to be
 * rewritten as a resumable state machine.
 *
 * Returns 1 on success, 0 on end-of-input (which makes `read` fail, as
 * it does on Unix). A frontend that cannot read at all should leave
 * this unset, and `read` will report that input is unavailable.
 */
typedef int (*ShReadFn)(char *buf, int cap);

/* `clear` has to be done BY the frontend -- there is no terminal to
 * send an escape to, and emitting a form feed just drew a glyph. A
 * frontend that can clear its display installs this; one that cannot
 * leaves it unset and `clear` says so rather than corrupting the
 * output. */
typedef void (*ShClearFn)(void);
void sh_set_clear(ShClearFn fn);
int  sh_clear_screen(void);      /* 1 if a frontend handled it */
void sh_set_reader(ShReadFn fn);
int  sh_read_line(char *buf, int cap);   /* 0 if no reader is installed */

/* Expands one word the way the tokenizer would -- variables, quotes,
 * arithmetic -- without running anything. `case` needs it, since its
 * subject is read as text rather than parsed as a command. */
void sh_expand_word(const char *in, char *out, int cap);

/* Start a session: sets the working directory and prints the banner. */
void sh_init(void);

/* Runs one command line. Returns 0 normally, or 1 if the user asked to
 * exit. The exit status of the command itself is available through
 * sh_last_status(). */
int  sh_run_line(const char *line);

int  sh_last_status(void);

/* Command history, oldest first. sh_history_count() entries are
 * available; sh_history_get(0) is the oldest. Frontends use these for
 * the up-arrow recall. */
int         sh_history_count(void);
const char *sh_history_get(int index);

/* Convenience for frontends: walks backwards through history.
 * `offset` 1 means the most recent command, 2 the one before it, and
 * so on. Returns NULL past the end. */
const char *sh_history_recall(int offset);

/* The prompt the frontend should display, e.g. "/System $ ". */
const char *sh_prompt(void);

/* Set by a program to add commands of its own; returns -1 for a name
 * it does not handle, else the command's exit status. */
extern int (*sh_extra_command)(int argc, char **argv);

/* Expands a PS1 string into `out`. Used by sh_prompt(), and by the
 * `prompt` command to preview a preset with this machine's real
 * directory instead of showing raw escape codes. */
void sh_expand_ps1(const char *ps1, char *out, int cap);
