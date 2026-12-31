/*
 * commands.h -- the built-in utilities.
 *
 * Compiled in rather than exec'd: Classic Mac OS has no fork/exec, so
 * there is nothing to launch. Everything else about them -- option
 * letters, argument order, exit status, what goes to output vs. an
 * error line -- follows the POSIX/Linux behaviour, including the GNU
 * extensions worth having (ls -h, grep -r, mkdir -p, rm -r).
 */
#pragma once

/* Runs one parsed command. `outFile`/`append`/`inFile` carry any
 * redirection the parser found. Returns the exit status, 0 on
 * success, as a shell does. */
int cmd_dispatch(int argc, char **argv,
                 const char *outFile, int append, const char *inFile);

/* fastfetch-style system summary; see fastfetch.c for which fields
 * Classic Mac OS can honestly answer for and which are omitted. */
int cmd_fastfetch(int argc, char **argv);

/* Built-in manual pages, in man.c. */
int cmd_man(int argc, char **argv);

/* Text-manipulation tools, in textutils.c. */
int do_unbin(int, char **);    int do_macbin(int, char **);
int do_binhex(int, char **);   int do_unbinhex(int, char **);
int do_unsit(int, char **);
int tu_sed(int, char **);      int tu_sort(int, char **);
int tu_uniq(int, char **);     int tu_cut(int, char **);
int tu_tr(int, char **);       int tu_nl(int, char **);
int tu_rev(int, char **);      int tu_tac(int, char **);
int tu_tee(int, char **);      int tu_fold(int, char **);
int tu_paste(int, char **);    int tu_comm(int, char **);
int tu_basename(int, char **); int tu_dirname(int, char **);
int tu_seq(int, char **);

/* Shared with textutils.c: the option parser and the output path, so
 * every tool honours redirection and colour identically. */
int  getopts_pub(int argc, char **argv, const char *valid, char *flags);
void tu_out(const char *s);
void tu_outf(const char *fmt, ...);

/* Loop control, set by break/continue and consumed by the script
 * executor. */
void sh_set_break(int n);
void sh_set_continue(int n);
int  sh_break_pending(void);
int  sh_continue_pending(void);
void sh_clear_loop_ctl(void);

/* Long commands (find, ls -R, grep -r, cp -r, rm -r) ask this between
 * entries and stop when it says so: ^C, or the SSH client is gone.
 * sshd sets the hook; without one it never says stop. */
extern int (*sh_stop_check)(void);
int sh_should_stop(void);

/* Shared with shell.c */
/* Whether `rm` moves to the Trash, from $RMTRASH. The shell reports
 * this at startup, because a delete that does not behave the way the
 * reader assumes is worth one line of warning. */
int         sh_rm_uses_trash(void);

const char *sh_cwd(void);
void        sh_set_cwd(const char *p);
void        sh_resolve(const char *in, char *out, int cap);
int         sh_fnmatch(const char *pat, const char *s);
