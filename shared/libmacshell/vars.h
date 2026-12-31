/*
 * vars.h -- POSIX shell variables.
 *
 * A fixed table, because the shell allocates nothing at run time: 32
 * variables, names to 31 characters, values to 127. That is generous
 * for a machine with a few hundred K and bounded, which matters more
 * than being unlimited.
 *
 * Supported, per POSIX 2.6 (Word Expansions):
 *
 *   NAME=value              assignment, persistent
 *   NAME=value command      assignment for that command only
 *   $NAME  ${NAME}          expansion
 *   ${NAME:-word}           use word if unset or null
 *   ${NAME:=word}           assign word if unset or null
 *   ${NAME:+word}           use word only if set and non-null
 *   ${NAME:?word}           error if unset or null
 *   ${#NAME}                string length
 *   $?  $$  $0  $#          special parameters
 *   export NAME[=value]     mark for the environment
 *   unset NAME              remove
 *   set                     list all, sorted
 *
 * The omitted forms are the ones that need a feature this shell does
 * not have: $1..$9 and "$@" require script arguments, and $! requires
 * background jobs, which need fork().
 */
#pragma once

#define VAR_MAX      32
#define VAR_NAME_MAX 31
#define VAR_VAL_MAX  127

/* NULL when unset. Special parameters are NOT handled here; the
 * expander deals with those, since they are computed rather than
 * stored. */
const char *var_get(const char *name);

/* Returns 0 on success, -1 if the table is full or the name is
 * invalid. A name must start with a letter or underscore and continue
 * with letters, digits or underscores -- POSIX 3.235. */
int  var_set(const char *name, const char *value);

/* Called after every successful var_set, with the name and new value.
 * A frontend uses this to APPLY a setting -- $FONT and $FONTSIZE have
 * to reach the window that draws the text, and the shell core knows
 * nothing about windows. NULL (the default) means nobody is
 * listening. Only one watcher; there is only ever one frontend. */
void var_watch(void (*fn)(const char *name, const char *value));
int  var_unset(const char *name);
int  var_export(const char *name);
int  var_is_exported(const char *name);
int  var_name_valid(const char *name);

/* Iteration, for `set` and `env`. Returns 0 past the end. */
int  var_count(void);
int  var_at(int index, const char **name, const char **value, int *exported);

/* Sorts the table by name, so `set` output is stable and comparable
 * between runs the way a real shell's is. */
void var_sort(void);
