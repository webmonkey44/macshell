/*
 * script.h -- running plain-text .sh scripts.
 *
 * Scripts are loaded whole rather than streamed, because control flow
 * needs to jump backwards (`while`) and forwards (`if`/`else`), and a
 * seekable line index is far cheaper than re-reading the file. The
 * lines go into one arena with an offset table, so a script of many
 * short lines costs what it actually uses rather than
 * lines x maximum-length.
 *
 * SUPPORTED
 *   #!/anything on line 1        ignored, as a shebang is on Unix
 *   # comments, blank lines
 *   sequential commands, all shell syntax the interactive shell has
 *   if / then / elif / else / fi
 *   while / do / done
 *   for NAME in WORDS / do / done
 *   test and [ ... ]
 *   $1..$9  $#  $@  $*  shift
 *   exit [N]
 *   . file   and   source file    (run in the current shell)
 *   sh file  and   ./file         (run with fresh positional parameters)
 *
 * NOT SUPPORTED, and each for a concrete reason rather than by
 * oversight:
 *   functions        would need a call stack the shell has no room for
 *   case/esac        pattern lists, worth adding later; nothing needs it yet
 *   pipelines |      there is no second process to pipe into without fork()
 *   &  background    same reason
 *   $(...)  backticks  command substitution needs to capture another
 *                    command's output, which again wants a subshell
 *
 * LIMITS: 8 KB of script text and 200 lines, nesting to 8 blocks, and
 * scripts may call scripts 4 deep. All fixed; the shell still
 * allocates nothing.
 */
#pragma once

#define SCRIPT_ARENA   8192
#define SCRIPT_LINES   200
#define SCRIPT_NEST    8
#define SCRIPT_DEPTH   4

/* Runs `path`. `argc`/`argv` become the positional parameters, with
 * argv[0] the script name. Returns the script's exit status.
 * `keepParams` non-zero runs it in the current shell without replacing
 * the positional parameters, which is what `.` and `source` do. */
int script_run(const char *path, int argc, char **argv, int keepParams);

/* Positional parameters, used by the expander for $1..$9, $# and $@. */
const char *script_param(int n);      /* n = 1..9; NULL if unset */
const char *script_name(void);        /* $0: the running script, or the shell */
int         script_param_count(void);
void        script_shift(int n);
void        script_set_params(int argc, char **argv);

/* Calls a shell function by name, binding argv as its positional
 * parameters. Returns -1 if no such function exists, so the caller can
 * fall through to "command not found". */
int  script_call_function(const char *name, int argc, char **argv);

/* Set by the `return` builtin. */
void sh_set_return(int n);

/* Set when a script runs `exit`, so the block executor unwinds. */
int  script_exiting(void);
void script_clear_exit(void);
int  script_exit_status(void);
